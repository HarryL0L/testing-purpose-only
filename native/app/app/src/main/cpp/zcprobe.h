// Could Android 17 draw straight into the phone's own screen buffers, without
// the viewer redrawing every frame? What that needs, tried once on the phone
// while Android 17 starts, for the Log screen:
//   1. buffers of the phone's allocator with plain (linear) rows, which is all
//      our GPU driver takes from outside, as a dma-buf that can be passed on
//   2. Android 17's driver drawing into one (gfx/nzcprobe.c), and the phone's
//      GPU and the CPU seeing that
//   3. such buffers shown by the phone's SurfaceFlinger as they are, and the
//      time each was shown; and whether the screen then goes to 120 Hz
#pragma once
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>
#include <GLES2/gl2ext.h>
#include <android/hardware_buffer.h>
#include <android/surface_control.h>
#include <android/sync.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/dma-buf.h>
#include <linux/sync_file.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <vector>

namespace zcprobe {

struct Log {
  FILE* f;
  __attribute__((format(printf, 2, 3))) void operator()(const char* fmt, ...) {
    va_list a;
    va_start(a, fmt);
    vfprintf(f, fmt, a);
    va_end(a);
    fputc('\n', f);
    fflush(f);  // a crash in the next step leaves the steps before it
  }
};

inline int64_t Now() {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000000000LL + t.tv_nsec;
}

struct Buf {
  AHardwareBuffer* ahb = nullptr;
  AHardwareBuffer_Desc d = {};
  int fd = -1;  // the pixels' dma-buf
  uint8_t* map = nullptr;
  size_t len = 0;
  uint32_t pitch() const { return d.stride * 4; }
  void Free() {
    if (map) munmap(map, len);
    if (fd >= 0) close(fd);
    if (ahb) AHardwareBuffer_release(ahb);
    *this = Buf();
  }
  void Sync(uint64_t f) const {
    struct dma_buf_sync s = {f};
    ioctl(fd, DMA_BUF_IOCTL_SYNC, &s);
  }
};

// The dma-bufs of a buffer: the NDK gives no access to the handle, but it
// sends one over a socket, as fds.
inline std::vector<int> Fds(AHardwareBuffer* ahb) {
  std::vector<int> out;
  int sv[2];
  if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, sv) != 0) return out;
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
        for (int i = 0; i < n; i++) out.push_back(reinterpret_cast<int*>(CMSG_DATA(c))[i]);
      }
    }
  }
  close(sv[0]);
  close(sv[1]);
  return out;
}

inline bool Alloc(uint32_t w, uint32_t h, uint64_t usage, Buf* b, std::string* note) {
  AHardwareBuffer_Desc d = {};
  d.width = w;
  d.height = h;
  d.layers = 1;
  d.format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
  d.usage = usage;
  int r = AHardwareBuffer_allocate(&d, &b->ahb);
  if (r != 0) {
    *note = "not given (" + std::to_string(r) + ")";
    return false;
  }
  AHardwareBuffer_describe(b->ahb, &b->d);
  std::vector<int> fds = Fds(b->ahb);
  *note = "stride " + std::to_string(b->d.stride) + ", fds";
  for (int fd : fds) {
    off_t size = lseek(fd, 0, SEEK_END);
    struct dma_buf_sync s = {DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ};
    bool dmabuf = ioctl(fd, DMA_BUF_IOCTL_SYNC, &s) == 0;
    if (dmabuf) {
      s.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
      ioctl(fd, DMA_BUF_IOCTL_SYNC, &s);
    }
    *note += (dmabuf ? " dma-buf:" : " other:") + std::to_string((long long)size);
#ifdef ZCPROBE_ANY_FD  // the test machine's buffers are memfds
    dmabuf = true;
#endif
    if (b->fd < 0 && dmabuf && size >= (off_t)b->pitch() * h) {
      b->fd = fd;
      b->len = (size_t)b->pitch() * h;
    } else {
      close(fd);
    }
  }
  if (b->fd < 0) return false;
  void* p = mmap(nullptr, b->len, PROT_READ | PROT_WRITE, MAP_SHARED, b->fd, 0);
  if (p == MAP_FAILED) {
    *note += std::string(", can't map: ") + strerror(errno);
    return false;
  }
  b->map = static_cast<uint8_t*>(p);
  return true;
}

// The phone's GPU, on a context without a window.
struct Gpu {
  EGLDisplay dpy = EGL_NO_DISPLAY;
  EGLContext ctx = EGL_NO_CONTEXT;
  EGLSurface surf = EGL_NO_SURFACE;
  bool Start() {
    dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    eglInitialize(dpy, nullptr, nullptr);
    const EGLint ca[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                         EGL_RED_SIZE, 8, EGL_NONE};
    EGLConfig cfg;
    EGLint n = 0;
    if (!eglChooseConfig(dpy, ca, &cfg, 1, &n) || n == 0) return false;
    const EGLint xa[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    const EGLint sa[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, xa);
    surf = eglCreatePbufferSurface(dpy, cfg, sa);
    return eglMakeCurrent(dpy, surf, surf, ctx);
  }
  void Stop() {
    if (dpy == EGL_NO_DISPLAY) return;
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (surf != EGL_NO_SURFACE) eglDestroySurface(dpy, surf);
    if (ctx != EGL_NO_CONTEXT) eglDestroyContext(dpy, ctx);
  }
  // Runs fn with the buffer as the render target.
  template <class F>
  bool With(const Buf& b, F fn) {
    auto client = reinterpret_cast<PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC>(eglGetProcAddress("eglGetNativeClientBufferANDROID"));
    auto create = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
    auto destroy = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
    auto target = reinterpret_cast<PFNGLEGLIMAGETARGETTEXTURE2DOESPROC>(eglGetProcAddress("glEGLImageTargetTexture2DOES"));
    if (!client || !create || !destroy || !target) return false;
    const EGLint ia[] = {EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE};
    EGLImageKHR im = create(dpy, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID, client(b.ahb), ia);
    if (im == EGL_NO_IMAGE_KHR) return false;
    GLuint tex, fbo;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    target(GL_TEXTURE_2D, im);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    bool ok = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (ok) fn();
    glFinish();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &tex);
    destroy(dpy, im);
    return ok;
  }
};

constexpr int kCell = 40;
inline uint32_t Cell(int cx, int cy) {  // RGBA in memory order
  return 0xff000000u | (uint32_t)((cx * 37 + cy * 11) & 255) | (uint32_t)((cy * 53 + 7) & 255) << 8 |
         (uint32_t)((cx * 91 + cy * 29) & 255) << 16;
}

// The phone's GPU draws a pattern; are the pixels where plain rows have them?
inline const char* Linear(Gpu& gpu, const Buf& b) {
  int cols = (b.d.width + kCell - 1) / kCell, rows = (b.d.height + kCell - 1) / kCell;
  bool drew = gpu.With(b, [&] {
    glEnable(GL_SCISSOR_TEST);
    for (int y = 0; y < rows; y++) {
      for (int x = 0; x < cols; x++) {
        uint32_t c = Cell(x, y);
        glScissor(x * kCell, y * kCell, kCell, kCell);
        glClearColor((c & 255) / 255.f, (c >> 8 & 255) / 255.f, (c >> 16 & 255) / 255.f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
      }
    }
    glDisable(GL_SCISSOR_TEST);
  });
  if (!drew) return "the phone's GPU can't draw into it";
  b.Sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
  int bad = 0;
  for (uint32_t y = 3; y < b.d.height; y += 17) {
    for (uint32_t x = 1; x < b.d.width; x += 13) {
      uint32_t v;
      memcpy(&v, b.map + (size_t)y * b.pitch() + x * 4, 4);
      if (v != Cell(x / kCell, y / kCell)) bad++;
    }
  }
  b.Sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
  return bad ? "NOT plain rows" : "plain rows";
}

// Android 17's GPU driver draws into it (nzcprobe, run from its root).
inline void Driver(Log& log, Gpu& gpu, const Buf& b, const std::string& dir, const std::atomic<bool>& run) {
  b.Sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
  memset(b.map, 0, b.len);
  b.Sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
  int p[2];
  if (pipe2(p, O_CLOEXEC) != 0) return;
  std::string sh = dir + "/run.sh", w = std::to_string(b.d.width), h = std::to_string(b.d.height),
              pitch = std::to_string(b.pitch());
  const char* argv[] = {"/system/bin/sh", sh.c_str(), "/data/local/tmp/nzcprobe",
                        "/apex/com.google.cf.vulkan/lib64/hw/vulkan.panvk.so", "3", w.c_str(), h.c_str(),
                        pitch.c_str(), nullptr};
  // Clear of 0..3 before they are filled
  int bfd = fcntl(b.fd, F_DUPFD_CLOEXEC, 10), out = fcntl(p[1], F_DUPFD_CLOEXEC, 10),
      null = fcntl(open("/dev/null", O_RDONLY | O_CLOEXEC), F_DUPFD_CLOEXEC, 10);
  pid_t pid = fork();
  if (pid == 0) {
    dup2(null, 0);
    dup2(out, 1);
    dup2(out, 2);
    dup2(bfd, 3);
    execv(argv[0], const_cast<char**>(argv));
    _exit(127);
  }
  close(p[1]);
  close(out);
  close(bfd);
  close(null);
  std::string s;
  int64_t end = Now() + 15000000000LL;
  bool done = false;
  while (pid > 0 && run && !done && Now() < end) {
    struct pollfd f = {p[0], POLLIN, 0};
    if (poll(&f, 1, 100) <= 0) continue;
    char buf[512];
    ssize_t n = read(p[0], buf, sizeof(buf));
    if (n > 0) s.append(buf, n);
    done = n == 0 || (n < 0 && errno != EINTR);
  }
  close(p[0]);
  if (pid > 0) {
    if (!done) kill(pid, SIGKILL);
    waitpid(pid, nullptr, 0);  // or Supervise reaps it: ends either way
  }
  if (s.size() > 1500) s = s.substr(s.size() - 1500);
  while (!s.empty() && s.back() == '\n') s.pop_back();
  log("2. Android 17's %s%s", s.empty() ? "driver: said nothing" : s.c_str(), done ? "" : " (stopped: took too long)");
  auto near = [](const uint8_t* v) {
    return abs(v[0] - 51) < 3 && abs(v[1] - 102) < 3 && abs(v[2] - 153) < 3 && v[3] == 255;
  };
  b.Sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
  int good = 0, all = 0;
  uint8_t first[4];
  memcpy(first, b.map, 4);
  for (uint32_t y = 0; y < b.d.height; y += 17)
    for (uint32_t x = 0; x < b.d.width; x += 13, all++) good += near(b.map + (size_t)y * b.pitch() + x * 4);
  b.Sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
  uint8_t px[4] = {};
  bool read = gpu.With(b, [&] { glReadPixels(b.d.width / 2, b.d.height / 2, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px); });
  log("   its picture: CPU sees %d of %d points right (first %d,%d,%d,%d); the phone's GPU %s (%d,%d,%d,%d)", good,
      all, first[0], first[1], first[2], first[3], !read ? "can't read it" : near(px) ? "sees it" : "sees something else",
      px[0], px[1], px[2], px[3]);
}

// Frames handed to the phone's SurfaceFlinger. Kept for good: its callbacks
// may still come after the test.
struct Shown {
  std::mutex mu;
  int pending = 0;
  std::vector<int64_t> latch;
  std::vector<int> present;  // fences
  int release = 0;           // frames with a release fence
  ASurfaceControl* sc = nullptr;
};

// The time between frames, from times of one kind (never mixed: they may be
// of different clocks).
inline std::string Every(const std::vector<int64_t>& t) {
  std::vector<float> iv;
  for (size_t i = 1; i < t.size(); i++)
    if (t[i] > t[i - 1]) iv.push_back((t[i] - t[i - 1]) / 1e6f);
  if (iv.empty()) return "none";
  std::sort(iv.begin(), iv.end());
  float m = iv[iv.size() / 2];
  char l[128];
  snprintf(l, sizeof(l), "every %.1f ms (%.0f per second; fastest %.1f, slowest 5%% %.1f; %zu frames)", m, 1000 / m,
           iv[0], iv[iv.size() * 95 / 100], t.size());
  return l;
}

inline void Rate(Log& log, const char* what, Shown* s, size_t from) {
  std::lock_guard<std::mutex> g(s->mu);
  std::vector<int64_t> latched, shown;
  for (size_t i = from; i < s->latch.size(); i++) {
    if (s->latch[i] > 0) latched.push_back(s->latch[i]);
    if (s->present[i] < 0) continue;
    struct sync_file_info* info = sync_file_info(s->present[i]);
    if (!info) continue;
    if (info->status == 1 && info->num_fences > 0) shown.push_back((int64_t)sync_get_fence_info(info)[0].timestamp_ns);
    sync_file_info_free(info);
  }
  log("   %s: taken %s; on the screen %s", what, Every(latched).c_str(), Every(shown).c_str());
}

inline void Show(Log& log, ANativeWindow* win, const std::vector<Buf>& bufs, const std::atomic<bool>& run) {
  auto* s = new Shown();
  s->sc = ASurfaceControl_createFromWindow(win, "a17-probe");
  if (!s->sc) {
    log("3. showing buffers: the phone gives no surface for it");
    return;
  }
  // API 30; the app's minimum is 29
  using SetRate = void (*)(ASurfaceTransaction*, ASurfaceControl*, float, int8_t);
  auto set_rate = reinterpret_cast<SetRate>(dlsym(RTLD_DEFAULT, "ASurfaceTransaction_setFrameRate"));
  int ww = ANativeWindow_getWidth(win), wh = ANativeWindow_getHeight(win);
  size_t mark = 0, fast = 0;
  int64_t t0 = Now();
  int i = 0;
  // 0.7 s as is, then 1.8 s asking for 120 Hz, of which the end counts (the
  // screen takes a moment to change over)
  for (; run && Now() - t0 < 2500000000LL; i++) {
    bool want = Now() - t0 > 700000000LL;
    {
      std::lock_guard<std::mutex> g(s->mu);
      if (want && !mark) mark = s->latch.size();
      if (Now() - t0 > 1700000000LL && !fast) fast = s->latch.size();
      s->pending++;
    }
    ASurfaceTransaction* t = ASurfaceTransaction_create();
    const Buf& b = bufs[i % bufs.size()];
    if (i == 0) {
      ASurfaceTransaction_setZOrder(t, s->sc, 1);
      ARect src = {0, 0, (int)b.d.width, (int)b.d.height}, dst = {0, 0, ww, wh};
      ASurfaceTransaction_setGeometry(t, s->sc, src, dst, 0);
      ASurfaceTransaction_setBufferTransparency(t, s->sc, ASURFACE_TRANSACTION_TRANSPARENCY_OPAQUE);
      ASurfaceTransaction_setVisibility(t, s->sc, ASURFACE_TRANSACTION_VISIBILITY_SHOW);
    }
    if (want && set_rate) set_rate(t, s->sc, 120.f, 0);
    ASurfaceTransaction_setBuffer(t, s->sc, b.ahb, -1);
    ASurfaceTransaction_setOnComplete(t, s, [](void* c, ASurfaceTransactionStats* st) {
      auto* s = static_cast<Shown*>(c);
      int rel = ASurfaceTransactionStats_getPreviousReleaseFenceFd(st, s->sc);
      if (rel >= 0) close(rel);
      std::lock_guard<std::mutex> g(s->mu);
      s->pending--;
      s->release += rel >= 0;
      s->latch.push_back(ASurfaceTransactionStats_getLatchTime(st));
      s->present.push_back(ASurfaceTransactionStats_getPresentFenceFd(st));
    });
    ASurfaceTransaction_apply(t);
    ASurfaceTransaction_delete(t);
    // At most three on their way
    for (int64_t end = Now() + 300000000LL; Now() < end;) {
      {
        std::lock_guard<std::mutex> g(s->mu);
        if (s->pending < 3) break;
      }
      usleep(300);
    }
  }
  usleep(150000);
  ASurfaceTransaction* t = ASurfaceTransaction_create();
  ASurfaceTransaction_setVisibility(t, s->sc, ASURFACE_TRANSACTION_VISIBILITY_HIDE);
  if (set_rate) set_rate(t, s->sc, 0.f, 0);
  ASurfaceTransaction_reparent(t, s->sc, nullptr);
  ASurfaceTransaction_apply(t);
  ASurfaceTransaction_delete(t);
  {
    std::lock_guard<std::mutex> g(s->mu);
    log("3. showing buffers: %d handed over, %zu shown, %d with a release fence; window %dx%d", i, s->latch.size(),
        s->release, ww, wh);
  }
  Rate(log, "as is", s, 0);
  Rate(log, set_rate ? "asking for 120 Hz" : "120 Hz can't be asked for", s, fast ? fast : mark);
  std::lock_guard<std::mutex> g(s->mu);
  for (int& f : s->present) {
    if (f >= 0) close(f);
    f = -1;
  }
}

// dir: Android 17's (run.sh, root). Once per install of this version: its log
// file stays, and a probe that crashed the app isn't tried again.
inline void Run(ANativeWindow* win, const std::string& dir, const std::atomic<bool>& run) {
  static const char kVersion[] = "zero-copy probe 1";
  std::string path = dir + "/root/data/local/tmp/zcprobe.log";
  char head[64] = {};
  if (FILE* f = fopen(path.c_str(), "re")) {
    if (!fgets(head, sizeof(head), f)) head[0] = 0;
    fclose(f);
  }
  if (!strncmp(head, kVersion, sizeof(kVersion) - 1)) return;
  Log log = {fopen(path.c_str(), "we")};
  if (!log.f) return;
  log("%s (if this is the last line or it ends early, the next step crashed)", kVersion);
  uint32_t w = ANativeWindow_getWidth(win), h = ANativeWindow_getHeight(win);
  Gpu gpu;
  if (gpu.Start()) {
    constexpr uint64_t kBase = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT;
    constexpr uint64_t kOverlay = 1ull << 11;  // COMPOSER_OVERLAY
    const struct {
      const char* name;
      uint64_t usage;
    } kinds[] = {
        {"CPU often, overlay", kBase | kOverlay | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN},
        {"CPU rarely, overlay", kBase | kOverlay | AHARDWAREBUFFER_USAGE_CPU_READ_RARELY | AHARDWAREBUFFER_USAGE_CPU_WRITE_RARELY},
        {"CPU often", kBase | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN},
        {"no CPU, overlay", kBase | kOverlay},
    };
    uint64_t use = 0;
    for (auto& k : kinds) {
      if (!run) break;
      Buf b;
      std::string note;
      const char* how = "unusable";
      if (Alloc(w, h, k.usage, &b, &note)) how = Linear(gpu, b);
      log("1. buffer (%s): %s; %s", k.name, note.c_str(), how);
      if (!use && !strcmp(how, "plain rows")) use = k.usage;
      b.Free();
    }
    std::vector<Buf> bufs(use ? 3 : 0);
    std::string note;
    for (auto& b : bufs)
      if (!Alloc(w, h, use, &b, &note)) use = 0;
    if (use && run) {
      Driver(log, gpu, bufs[0], dir, run);
      for (auto& b : bufs) {  // black, like the screen it covers
        b.Sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
        for (size_t i = 0; i < b.len; i += 4) memcpy(b.map + i, "\0\0\0\xff", 4);
        b.Sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
      }
      if (run) Show(log, win, bufs, run);
    } else if (run) {
      log("no buffer with plain rows: the rest wasn't tried");
    }
    for (auto& b : bufs) b.Free();
  } else {
    log("the phone's GPU doesn't start without a window");
  }
  gpu.Stop();
  if (run) log("done");
  fclose(log.f);
  if (!run) unlink(path.c_str());  // the app was left: next time
}

}  // namespace zcprobe
