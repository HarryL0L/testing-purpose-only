// Zero copy: Android 17's finished frames go to the phone's SurfaceFlinger as
// they are, without the viewer drawing them again.
//
// The phone only shows buffers of its own allocator. So when Android 17's
// SurfaceFlinger allocates its screen buffers, nalloc (gfx/nalloc.cpp) gets
// them from this app (Serve, socket @nscreen): AHardwareBuffers with plain
// rows, passed on as dma-bufs. A frame in one of them is put on a surface
// above the app's own (Screen). Anything that can't go this way is drawn by
// the viewer as before.
#pragma once
#include <android/choreographer.h>
#include <android/hardware_buffer.h>
#include <android/looper.h>
#include <android/surface_control.h>
#include <android/sync.h>
#include <dlfcn.h>
#include <linux/sync_file.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "gpustart.h"
#include "nviewer.h"

namespace zerocopy {

inline std::atomic<int> g_rate{0};  // Android 17's frame rate, or 0
inline std::atomic<bool> g_on{true};  // the Log screen's switch

inline int64_t Now() {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000000000LL + t.tv_nsec;
}

// ------------------------------------------------------------- the buffers

inline std::mutex g_mu;
inline std::map<uint64_t, AHardwareBuffer*> g_bufs;  // by nalloc's id
inline std::vector<uint64_t> g_order;                // oldest first
constexpr size_t kMaxBuffers = 12;                   // SurfaceFlinger has 4; more after it restarts

// A reference to buffer `id` (release it), or null: not one of ours.
inline AHardwareBuffer* Find(uint64_t id) {
  std::lock_guard<std::mutex> g(g_mu);
  auto it = g_bufs.find(id);
  if (it == g_bufs.end()) return nullptr;
  AHardwareBuffer_acquire(it->second);
  return it->second;
}

// The pixels' dma-buf: the NDK gives no access to a buffer's handle, but it
// sends one over a socket, as fds. The first that is large enough.
inline int PixelFd(AHardwareBuffer* ahb, uint64_t bytes) {
  int sv[2], out = -1;
  if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, sv) != 0) return -1;
  if (AHardwareBuffer_sendHandleToUnixSocket(ahb, sv[0]) == 0) {
    char data[4096];
    alignas(struct cmsghdr) char control[CMSG_SPACE(64 * sizeof(int))];
    struct iovec iov = {data, sizeof(data)};
    struct msghdr m = {};
    m.msg_iov = &iov;
    m.msg_iovlen = 1;
    m.msg_control = control;
    m.msg_controllen = sizeof(control);
    if (recvmsg(sv[1], &m, MSG_CMSG_CLOEXEC) > 0) {
      for (struct cmsghdr* c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
        if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) continue;
        int n = (int)((c->cmsg_len - CMSG_LEN(0)) / sizeof(int));
        for (int i = 0; i < n; i++) {
          int fd;
          memcpy(&fd, CMSG_DATA(c) + i * sizeof(int), sizeof(fd));
          off_t size = lseek(fd, 0, SEEK_END);
          if (out < 0 && size > 0 && (uint64_t)size >= bytes) {
            out = fd;
          } else {
            close(fd);
          }
        }
      }
    }
  }
  close(sv[0]);
  close(sv[1]);
  return out;
}

// One buffer for nalloc: `bytes` long with rows of `stride` pixels, or -1.
// nalloc keeps its metadata behind the pixels, so the buffer is a few rows
// taller than the screen (Screen shows only the picture).
inline int Allocate(const nscreen_request& r) {
  if (!g_on || r.format != 1 || r.width == 0 || r.width > 8192 || r.stride < r.width ||
      r.bytes == 0 || r.bytes > 256u << 20) return -1;
  uint64_t row = (uint64_t)r.stride * 4;
  AHardwareBuffer_Desc d = {};
  d.width = r.width;
  d.height = (uint32_t)((r.bytes + row - 1) / row);
  d.layers = 1;
  d.format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
  // Asking for CPU access is what makes the phone's allocator use plain rows
  // (without it: compressed, which Android 17's driver can't take).
  d.usage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT |
            (1ull << 11) /* COMPOSER_OVERLAY */ | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN |
            AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN;
  AHardwareBuffer* ahb = nullptr;
  if (AHardwareBuffer_allocate(&d, &ahb) != 0) return -1;
  AHardwareBuffer_describe(ahb, &d);
  int fd = d.stride == r.stride ? PixelFd(ahb, r.bytes) : -1;
  if (fd < 0) {
    AHardwareBuffer_release(ahb);
    return -1;
  }
  std::lock_guard<std::mutex> g(g_mu);
  if (g_order.size() >= kMaxBuffers) {
    AHardwareBuffer_release(g_bufs[g_order[0]]);
    g_bufs.erase(g_order[0]);
    g_order.erase(g_order.begin());
  }
  g_bufs[r.id] = ahb;
  g_order.push_back(r.id);
  return fd;
}

// Serves @nscreen for good (a thread of its own).
inline void Serve() {
  int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
  struct sockaddr_un addr = {};
  addr.sun_family = AF_UNIX;
  memcpy(addr.sun_path + 1, NSCREEN_SOCKET, strlen(NSCREEN_SOCKET));  // abstract
  socklen_t len = offsetof(struct sockaddr_un, sun_path) + 1 + strlen(NSCREEN_SOCKET);
  if (s < 0 || bind(s, reinterpret_cast<struct sockaddr*>(&addr), len) != 0 || listen(s, 4) != 0) {
    if (s >= 0) close(s);
    return;
  }
  while (true) {
    int c = accept4(s, nullptr, nullptr, SOCK_CLOEXEC);
    if (c < 0) {
      usleep(10000);
      continue;
    }
    struct ucred who = {};
    socklen_t wl = sizeof(who);
    struct timeval tv = {1, 0};
    setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    nscreen_request r;
    // Abstract sockets are open to every app on the phone: only our own
    if (getsockopt(c, SOL_SOCKET, SO_PEERCRED, &who, &wl) == 0 && who.uid == getuid() &&
        recv(c, &r, sizeof(r), 0) == sizeof(r) && r.magic == NSCREEN_MAGIC) {
      int fd = Allocate(r);
      uint32_t reply = NSCREEN_MAGIC;
      struct iovec iov = {&reply, sizeof(reply)};
      struct msghdr m = {};
      alignas(struct cmsghdr) char control[CMSG_SPACE(sizeof(int))];
      m.msg_iov = &iov;
      m.msg_iovlen = 1;
      if (fd >= 0) {
        m.msg_control = control;
        m.msg_controllen = sizeof(control);
        struct cmsghdr* h = CMSG_FIRSTHDR(&m);
        h->cmsg_level = SOL_SOCKET;
        h->cmsg_type = SCM_RIGHTS;
        h->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(h), &fd, sizeof(int));
      }
      sendmsg(c, &m, MSG_NOSIGNAL);
      if (fd >= 0) close(fd);
    }
    close(c);
  }
}

// ------------------------------------------------------- the phone's vsync

// Sent along with each ack: Android 17's vsync follows the phone's, or the
// two would drift past each other and drop or repeat a frame each time.
inline std::atomic<int64_t> g_vsync{0}, g_period{0}, g_wanted{0};

struct Ticker {
  AChoreographer* ch = nullptr;
  bool posted = false;
  int64_t last = 0, deltas[8] = {};
  int n = 0;

  static void Tick(int64_t t, void* p) {
    auto* k = static_cast<Ticker*>(p);
    int64_t d = t - k->last;
    if (d > 4000000 && d < 40000000) {  // the shortest of a few: callbacks can skip a vsync
      k->deltas[k->n++ % 8] = d;
      if (k->n >= 8) g_period = *std::min_element(k->deltas, k->deltas + 8);
    }
    k->last = t;
    g_vsync = t;
    k->posted = false;
    k->Post();
  }
  void Post() {
    if (posted || Now() - g_wanted > 1000000000LL) return;  // nothing moves: let the phone sleep
    posted = true;
    AChoreographer_postFrameCallback64(ch, Tick, this);
  }
};

inline std::atomic<ALooper*> g_vsync_looper{nullptr};

// One thread for the life of the app, asleep while nothing moves. Nobody waits
// for it: with the phone's screen off a callback may not come for hours.
inline void FollowVsync() {
  static std::once_flag once;
  std::call_once(once, [] {
    std::thread([] {
      static Ticker k;
      ALooper* looper = ALooper_prepare(0);
      k.ch = AChoreographer_getInstance();
      g_vsync_looper = looper;
      for (;;) {
        k.Post();
        ALooper_pollOnce(-1, nullptr, nullptr, nullptr);
      }
    }).detach();
  });
}

inline void SendAck(int sock, uint32_t frame) {
  int64_t now = Now();
  // The ticks stop a second after the last ack
  bool idle = now - g_wanted.exchange(now) > 900000000LL;
  ALooper* looper = g_vsync_looper;
  if (idle && looper) ALooper_wake(looper);
  nviewer_ack a = {NVIEWER_ACK, frame, g_vsync, g_period};
  send(sock, &a, sizeof(a), MSG_NOSIGNAL | MSG_DONTWAIT);
}

// -------------------------------------------------------------- the screen

// A real fence (sync file) can go along with the buffer; anything else that
// polls (PanVK on this kernel may give an eventfd) is waited for here.
inline bool IsFence(int fd) {
  struct sync_file_info* i = sync_file_info(fd);
  if (!i) return false;
  sync_file_info_free(i);
  return true;
}

inline int64_t SignalTime(int fd) {
  int64_t t = 0;
  if (struct sync_file_info* i = sync_file_info(fd)) {
    if (i->status == 1 && i->num_fences > 0) t = (int64_t)sync_get_fence_info(i)[0].timestamp_ns;
    sync_file_info_free(i);
  }
  return t;
}

class Screen : public std::enable_shared_from_this<Screen> {
 public:
  static std::shared_ptr<Screen> Make(ANativeWindow* win) {
    ASurfaceControl* sc = ASurfaceControl_createFromWindow(win, "android17");
    if (!sc) return nullptr;
    auto s = std::make_shared<Screen>();
    s->sc_ = sc;
    return s;
  }
  ~Screen() {
    if (present_ >= 0) close(present_);
    if (sc_) ASurfaceControl_release(sc_);
  }

  void SetSocket(int sock) {
    std::lock_guard<std::mutex> g(mu_);
    sock_ = sock;
  }

  // Shows the picture (w x h) of the buffer at dst. Takes the fence. Its
  // predecessors are acked when the phone has let go of them.
  void Show(AHardwareBuffer* ahb, uint32_t frame, int w, int h, const ARect& dst, int fence) {
    ASurfaceTransaction* t = ASurfaceTransaction_create();
    if (!shown_ || memcmp(&dst, &dst_, sizeof(dst)) != 0) {
      ARect src = {0, 0, w, h};
      ASurfaceTransaction_setZOrder(t, sc_, 1);
      ASurfaceTransaction_setGeometry(t, sc_, src, dst, 0);
      ASurfaceTransaction_setBufferTransparency(t, sc_, ASURFACE_TRANSACTION_TRANSPARENCY_OPAQUE);
      ASurfaceTransaction_setVisibility(t, sc_, ASURFACE_TRANSACTION_VISIBILITY_SHOW);
      // The window asks for the phone's 120 Hz mode, but the phone mostly
      // stayed at 60: the layer the picture is in asks as well (Android 11).
      using SetFrameRate = void (*)(ASurfaceTransaction*, ASurfaceControl*, float, int8_t);
      static auto set_rate =
          (SetFrameRate)dlsym(RTLD_DEFAULT, "ASurfaceTransaction_setFrameRate");
      if (int rate = g_rate; rate > 0 && set_rate)
        set_rate(t, sc_, (float)rate, 0 /* COMPATIBILITY_DEFAULT */);
      dst_ = dst;
      shown_ = true;
    }
    ASurfaceTransaction_setBuffer(t, sc_, ahb, fence);
    {
      std::lock_guard<std::mutex> g(mu_);
      waiting_[frame] = Now();
    }
    ASurfaceTransaction_setOnComplete(t, new Context{shared_from_this(), frame}, OnComplete);
    ASurfaceTransaction_apply(t);
    ASurfaceTransaction_delete(t);
  }

  void Hide() {
    if (!shown_) return;
    shown_ = false;
    ASurfaceTransaction* t = ASurfaceTransaction_create();
    ASurfaceTransaction_setVisibility(t, sc_, ASURFACE_TRANSACTION_VISIBILITY_HIDE);
    ASurfaceTransaction_apply(t);
    ASurfaceTransaction_delete(t);
  }

  void Remove() {
    SetSocket(-1);
    Hide();
    ASurfaceTransaction* t = ASurfaceTransaction_create();
    ASurfaceTransaction_reparent(t, sc_, nullptr);
    ASurfaceTransaction_apply(t);
    ASurfaceTransaction_delete(t);
  }

  // The phone hasn't answered for a frame in 2 s.
  bool Stuck() {
    std::lock_guard<std::mutex> g(mu_);
    return !waiting_.empty() && Now() - waiting_.begin()->second > 2000000000LL;
  }

  // For the smoothness log: what reached the screen since the last call.
  std::string Stats() {
    std::lock_guard<std::mutex> g(mu_);
    std::string r;
    if (gaps_.size() >= 10) {
      double sum = 0;
      for (float v : gaps_) sum += v;
      std::sort(gaps_.begin(), gaps_.end());
      std::sort(taken_.begin(), taken_.end());
      std::sort(late_.begin(), late_.end());
      auto at = [](const std::vector<float>& v, float q) {
        return v.empty() ? 0.f : v[std::min(v.size() - 1, (size_t)(v.size() * q))];
      };
      char l[320];
      snprintf(l, sizeof(l),
               "; zero copy: on the screen %.1f fps, gap median %.1f, slowest 5%% %.1f ms; "
               "taken after %.1f, %.1f ms, shown after %.1f, %.1f ms; asked for %d Hz, "
               "the phone's vsync %.1f ms",
               gaps_.size() * 1000 / sum, at(gaps_, .5f), at(gaps_, .95f), at(taken_, .5f),
               at(taken_, .95f), at(late_, .5f), at(late_, .95f), g_rate.load(),
               g_period / 1e6);
      r = l;
    }
    gaps_.clear();
    taken_.clear();
    late_.clear();
    return r;
  }

 private:
  struct Context {
    std::shared_ptr<Screen> s;
    uint32_t frame;
  };

  // The phone has put frame N on its way to the screen: every buffer shown
  // before is free once its release fence signals.
  static void OnComplete(void* p, ASurfaceTransactionStats* st) {
    std::unique_ptr<Context> c(static_cast<Context*>(p));
    Screen& s = *c->s;
    int64_t latch = ASurfaceTransactionStats_getLatchTime(st);
    int present = ASurfaceTransactionStats_getPresentFenceFd(st);
    int release = ASurfaceTransactionStats_getPreviousReleaseFenceFd(st, s.sc_);
    if (release >= 0) {
      struct pollfd f = {release, POLLIN, 0};
      while (poll(&f, 1, 100) < 0 && errno == EINTR) {
      }
      close(release);
    }
    std::lock_guard<std::mutex> g(s.mu_);
    if (s.sock_ >= 0) SendAck(s.sock_, c->frame - 1);
    int64_t handed = 0;
    auto it = s.waiting_.find(c->frame);
    if (it != s.waiting_.end()) handed = it->second;
    s.waiting_.erase(s.waiting_.begin(), s.waiting_.upper_bound(c->frame));
    if (handed && latch > handed) s.taken_.push_back((latch - handed) / 1e6f);
    // The previous frame's present fence has signaled by now
    if (s.present_ >= 0) {
      int64_t t = SignalTime(s.present_);
      close(s.present_);
      if (t > 0) {
        if (s.last_ && t > s.last_ && t - s.last_ < 400000000LL)
          s.gaps_.push_back((t - s.last_) / 1e6f), gpustart::Shown(t, s.last_, g_period);
        if (s.handed_ && t > s.handed_) s.late_.push_back((t - s.handed_) / 1e6f);
        s.last_ = t;
      }
    }
    s.present_ = present;
    s.handed_ = handed;
  }

  ASurfaceControl* sc_ = nullptr;
  bool shown_ = false;  // viewer thread only, as dst_
  ARect dst_ = {};
  std::mutex mu_;
  int sock_ = -1;
  std::map<uint32_t, int64_t> waiting_;  // frames the phone has yet to answer: when handed over
  int present_ = -1;                     // the last frame's fence, and when it was handed over
  int64_t handed_ = 0, last_ = 0;
  std::vector<float> gaps_, taken_, late_;  // ms
};

}  // namespace zerocopy
