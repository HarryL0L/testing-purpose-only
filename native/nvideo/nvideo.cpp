/*
 * nvideo: the phone's own video decoders for Android 17. Runs in the app, with
 * the phone's public MediaCodec API (libmediandk), and serves
 * ROOT/dev/socket/nvideo: Android 17's side is the codec service c2phone.cpp,
 * the protocol nvideo_proto.h. A picture is written once, from the decoder's
 * buffer straight into the graphics buffer Android 17 shows.
 *
 * Each decoder has three threads: one reads the socket (and writes the
 * pictures), one gives the decoder its input, one waits for its output.
 */
#include "nvideo.h"

#include <linux/dma-buf.h>
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/un.h>
#include <time.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "nv_io.h"
#include "yuv_copy.h"

#ifdef __ANDROID__
#include <android/log.h>
#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "nvideo", __VA_ARGS__)
#else
#define LOG(...) (fprintf(stderr, "nvideo: " __VA_ARGS__), fputc('\n', stderr))
#endif

namespace {


constexpr int32_t kYuv420Flexible = 0x7f420888;

int64_t NowUs() {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000000ll + t.tv_nsec / 1000;
}

// What the decoder says of its output (MediaCodec's "image-data", MediaImage2).
struct MediaImage2 {
  uint32_t type, planes, width, height, bit_depth, bit_depth_allocated;
  struct {
    uint32_t offset;
    int32_t col_inc, row_inc;
    uint32_t hsub, vsub;
  } plane[4];
};

struct Picture {
  nv_output about = {};
  size_t need = 0;  // bytes
  size_t at[3];
  int step[3], stride[3];  // y, cb, cr
  bool ok = false;
};

int32_t Int(AMediaFormat* f, const char* key, int32_t otherwise) {
  int32_t v;
  return AMediaFormat_getInt32(f, key, &v) ? v : otherwise;
}

Picture Describe(AMediaFormat* f) {
  Picture p;
  int32_t w = Int(f, "width", 0), h = Int(f, "height", 0);
  int32_t left = 0, top = 0, right = w - 1, bottom = h - 1;
  if (!AMediaFormat_getRect(f, "crop", &left, &top, &right, &bottom)) {
    left = Int(f, "crop-left", 0);
    top = Int(f, "crop-top", 0);
    right = Int(f, "crop-right", w - 1);
    bottom = Int(f, "crop-bottom", h - 1);
  }
  p.about.width = right - left + 1;
  p.about.height = bottom - top + 1;
  p.about.range = Int(f, "color-range", 0);
  p.about.standard = Int(f, "color-standard", 0);
  p.about.transfer = Int(f, "color-transfer", 0);
  if (w <= 0 || h <= 0 || left < 0 || top < 0 || right >= w || bottom >= h || p.about.width <= 0 ||
      p.about.height <= 0 || w > 16384 || h > 16384)
    return p;
  int32_t color = Int(f, "color-format", 0);
  int64_t stride = Int(f, "stride", w), rows = Int(f, "slice-height", h);
  if (stride < w) stride = w;
  if (rows < h) rows = h;
  int64_t at[3], step[3] = {1, 1, 1}, line[3] = {stride, stride, stride};
  void* data = nullptr;
  size_t size = 0;
  MediaImage2 m;
  if (AMediaFormat_getBuffer(f, "image-data", &data, &size) && size >= sizeof(m)) {
    memcpy(&m, data, sizeof(m));
    // 10 bits in 16 (P010): the upper byte of each, as AOSP's decoders show them
    bool ten = m.bit_depth == 10 && m.bit_depth_allocated == 16;
    if (m.type != 1 || m.planes != 3 || (!ten && (m.bit_depth != 8 || m.bit_depth_allocated != 8)) ||
        m.plane[0].hsub != 1 || m.plane[0].vsub != 1 || m.plane[1].hsub != 2 || m.plane[1].vsub != 2 ||
        m.plane[2].hsub != 2 || m.plane[2].vsub != 2) {
      LOG("a picture of type %u, %u planes, %u bits: not one this copies", m.type, m.planes, m.bit_depth);
      return p;
    }
    for (int i = 0; i < 3; i++) {
      at[i] = m.plane[i].offset + (ten ? 1 : 0);
      step[i] = m.plane[i].col_inc;
      line[i] = m.plane[i].row_inc;
    }
  } else if (color == 19 /* YUV420Planar */) {
    at[0] = 0;
    at[1] = stride * rows;
    line[1] = line[2] = (stride + 1) / 2;
    at[2] = at[1] + line[1] * ((rows + 1) / 2);
  } else if (color == 21 /* YUV420SemiPlanar */) {
    at[0] = 0;
    at[1] = stride * rows;
    at[2] = at[1] + 1;
    step[1] = step[2] = 2;
  } else {
    LOG("a picture in colour format %#x, without a layout", color);
    return p;
  }
  for (int i = 0; i < 3; i++) {
    int64_t cols = i ? (p.about.width + 1) / 2 : p.about.width;
    int64_t lines = i ? (p.about.height + 1) / 2 : p.about.height;
    if (step[i] < 1 || step[i] > 4 || line[i] < (cols - 1) * step[i] + 1) return p;
    p.at[i] = static_cast<size_t>(at[i] + (i ? top / 2 : top) * line[i] + (i ? left / 2 : left) * step[i]);
    p.step[i] = static_cast<int>(step[i]);
    p.stride[i] = static_cast<int>(line[i]);
    size_t end = p.at[i] + static_cast<size_t>((lines - 1) * line[i] + (cols - 1) * step[i] + 1);
    if (end > p.need) p.need = end;
  }
  p.ok = true;
  return p;
}

// Work that a flush has to wait for, and that waits for a flush.
class Gate {
 public:
  void Enter() {
    std::unique_lock<std::mutex> l(m_);
    cv_.wait(l, [this] { return !closed_; });
    inside_++;
  }
  void Leave() {
    std::lock_guard<std::mutex> l(m_);
    if (--inside_ == 0) cv_.notify_all();
  }
  void Close() {
    std::unique_lock<std::mutex> l(m_);
    closed_ = true;
    cv_.wait(l, [this] { return inside_ == 0; });
  }
  void Open() {
    std::lock_guard<std::mutex> l(m_);
    closed_ = false;
    cv_.notify_all();
  }

 private:
  std::mutex m_;
  std::condition_variable cv_;
  int inside_ = 0;
  bool closed_ = false;
};

class Session {
 public:
  explicit Session(int s) : s_(s) {}

  void Run() {
    if (Open()) {
      std::thread in([this] { Inputs(); });
      std::thread out([this] { Outputs(); });
      Read();
      {
        std::lock_guard<std::mutex> l(m_);
        ending_ = true;
      }
      cv_.notify_all();
      in.join();
      out.join();
      AMediaCodec_stop(codec_);
    }
    if (codec_) AMediaCodec_delete(codec_);
    for (auto& m : maps_) munmap(m.at, m.size);
    close(s_);
    if (shown_) LOG("%s closed after %lld pictures", name_.c_str(), static_cast<long long>(shown_));
  }

 private:
  struct Input { int64_t ts; uint32_t flags; std::vector<uint8_t> data; };
  struct Output { ssize_t index; Picture picture; AMediaCodecBufferInfo info; };
  struct Map { uint64_t buffer; uint8_t* at; size_t size; };

  bool Send(const nv_msg& m) {
    std::lock_guard<std::mutex> l(send_);
    return nv_send(s_, m);
  }

  void Fail(const char* what, int status) {
    if (failed_.exchange(true)) return;
    LOG("%s: %s (%d)", name_.c_str(), what, status);
    nv_msg m = {};
    m.type = NV_ERROR;
    m.status = status ? status : -1;
    Send(m);
  }

  bool Open() {
    nv_msg m;
    std::string text;
    if (!nv_recv(s_, &m) || m.type != NV_OPEN || m.size == 0 || m.size > NVIDEO_MAX_NAME) return false;
    text.resize(m.size);
    if (!nv_read(s_, &text[0], m.size)) return false;
    size_t space = text.find(' ');  // "NAME MIME"
    if (space == std::string::npos) return false;
    name_ = text.substr(0, space);
    std::string mime = text.substr(space + 1);
    const nv_open o = m.open;
    nv_msg reply = {};
    reply.type = NV_OPENED;
    reply.status = -1;
    int64_t t0 = NowUs();
    codec_ = AMediaCodec_createCodecByName(name_.c_str());
    if (codec_) {
      AMediaFormat* f = AMediaFormat_new();
      AMediaFormat_setString(f, "mime", mime.c_str());
      AMediaFormat_setInt32(f, "width", o.width);
      AMediaFormat_setInt32(f, "height", o.height);
      if (o.max_width > 0 && o.max_height > 0) {
        AMediaFormat_setInt32(f, "max-width", o.max_width);
        AMediaFormat_setInt32(f, "max-height", o.max_height);
      }
      if (o.max_input > 0) AMediaFormat_setInt32(f, "max-input-size", o.max_input);
      if (o.fps > 0) AMediaFormat_setInt32(f, "frame-rate", o.fps);
      AMediaFormat_setInt32(f, "color-format", kYuv420Flexible);
      AMediaFormat_setInt32(f, "priority", 0);  // real time
      media_status_t st = AMediaCodec_configure(codec_, f, nullptr, nullptr, 0);
      if (st == AMEDIA_OK) st = AMediaCodec_start(codec_);
      reply.status = st;
      AMediaFormat_delete(f);
    }
    LOG("%s (%s) %dx%d: %s, %lld ms", name_.c_str(), mime.c_str(), o.width, o.height,
        reply.status == 0 ? "the phone's decoder runs" : codec_ ? "wouldn't start" : "no such decoder",
        static_cast<long long>((NowUs() - t0) / 1000));
    return Send(reply) && reply.status == 0;
  }

  void Read() {
    nv_msg m;
    int fd;
    while (nv_recv(s_, &m, &fd)) {
      if (m.type == NV_INPUT) {
        if (fd >= 0) close(fd);
        if (m.size > NVIDEO_MAX_INPUT) return;
        Input i{m.ts, m.flags, std::vector<uint8_t>(m.size)};
        if (m.size && !nv_read(s_, i.data.data(), m.size)) return;
        std::lock_guard<std::mutex> l(m_);
        inputs_.push_back(std::move(i));
        cv_.notify_all();
      } else if (m.size) {
        if (fd >= 0) close(fd);
        return;
      } else if (m.type == NV_RENDER) {
        Render(m, fd);
      } else if (m.type == NV_FLUSH) {
        if (fd >= 0) close(fd);
        Flush(m.gen);
      } else {
        if (fd >= 0) close(fd);
        return;
      }
    }
  }

  void Flush(uint32_t gen) {
    {
      std::lock_guard<std::mutex> l(m_);
      inputs_.clear();
      flushing_ = true;
    }
    cv_.notify_all();
    gate_.Close();
    media_status_t st = AMediaCodec_flush(codec_);
    {
      std::lock_guard<std::mutex> l(m_);
      outputs_.clear();  // the decoder has those buffers back
      sent_.clear();
      gen_ = gen;
      ended_ = false;
      flushing_ = false;
    }
    cv_.notify_all();
    gate_.Open();
    if (st != AMEDIA_OK) Fail("flush", st);
  }

  void Inputs() {
    for (;;) {
      Input i;
      {
        std::unique_lock<std::mutex> l(m_);
        cv_.wait(l, [this] { return ending_ || (!inputs_.empty() && !flushing_); });
        if (ending_) return;
      }
      gate_.Enter();
      bool have = false;
      {
        std::lock_guard<std::mutex> l(m_);
        if (!inputs_.empty() && !flushing_) {
          i = std::move(inputs_.front());
          inputs_.pop_front();
          have = true;
        }
      }
      if (have) Give(i);
      gate_.Leave();
    }
  }

  // One input to the decoder, in pieces if its buffers are smaller.
  void Give(const Input& i) {
    size_t done = 0;
    do {
      ssize_t b;
      while ((b = AMediaCodec_dequeueInputBuffer(codec_, 10000)) == AMEDIACODEC_INFO_TRY_AGAIN_LATER) {
        std::lock_guard<std::mutex> l(m_);
        if (ending_ || flushing_) return;
      }
      if (b < 0) return Fail("no input buffer", static_cast<int>(b));
      size_t room = 0;
      uint8_t* to = AMediaCodec_getInputBuffer(codec_, static_cast<size_t>(b), &room);
      if (!to || (room == 0 && !i.data.empty())) return Fail("an input buffer of no size", 0);
      size_t n = i.data.size() - done < room ? i.data.size() - done : room;
      if (n) memcpy(to, i.data.data() + done, n);
      done += n;
      uint32_t flags = 0;
      if (i.flags & NV_FLAG_CONFIG) flags |= AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG;
      if (done < i.data.size()) flags |= AMEDIACODEC_BUFFER_FLAG_PARTIAL_FRAME;
      else if (i.flags & NV_FLAG_EOS) flags |= AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM;
      if (!(i.flags & NV_FLAG_CONFIG)) {
        std::lock_guard<std::mutex> l(m_);
        if (sent_.size() > 256) sent_.erase(sent_.begin());
        sent_[i.ts] = NowUs();
      }
      media_status_t st = AMediaCodec_queueInputBuffer(codec_, static_cast<size_t>(b), 0, n,
                                                       static_cast<uint64_t>(i.ts), flags);
      if (st != AMEDIA_OK) return Fail("queueing input", st);
    } while (done < i.data.size());
  }

  void Outputs() {
    Picture now;
    for (;;) {
      {
        std::unique_lock<std::mutex> l(m_);
        // nothing comes after the end of the stream, until a flush
        cv_.wait(l, [this] { return ending_ || (!flushing_ && !ended_ && !failed_); });
        if (ending_) return;
      }
      gate_.Enter();
      AMediaCodecBufferInfo info;
      ssize_t b = AMediaCodec_dequeueOutputBuffer(codec_, &info, 10000);
      if (b == AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED) {
        AMediaFormat* f = AMediaCodec_getOutputFormat(codec_);
        now = Describe(f);
        if (!now.ok || shown_ == 0) LOG("%s gives %s", name_.c_str(), AMediaFormat_toString(f));
        AMediaFormat_delete(f);
      } else if (b >= 0) {
        Got(Output{b, now, info});
      } else if (b != AMEDIACODEC_INFO_TRY_AGAIN_LATER && b != AMEDIACODEC_INFO_OUTPUT_BUFFERS_CHANGED) {
        Fail("decoding", static_cast<int>(b));
      }
      gate_.Leave();
    }
  }

  void Got(Output o) {
    nv_msg m = {};
    m.type = NV_OUTPUT;
    m.ts = o.info.presentationTimeUs;
    bool eos = o.info.flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM;
    bool picture = o.info.size > 0 && !(o.info.flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG);
    if (eos) m.flags |= NV_FLAG_EOS;
    if (picture && !o.picture.ok) return Fail("a picture this can't copy", 0);
    {
      std::lock_guard<std::mutex> l(m_);
      m.gen = gen_;
      if (eos) ended_ = true;
      if (picture) {
        m.id = ++next_id_;
        m.output = o.picture.about;
        auto t = sent_.find(m.ts);
        if (t != sent_.end()) {
          m.output.decode_us = static_cast<int32_t>(NowUs() - t->second);
          sent_.erase(t);
        }
        outputs_[m.id] = o;
      }
    }
    if (!picture) AMediaCodec_releaseOutputBuffer(codec_, static_cast<size_t>(o.index), false);
    if (picture || eos) Send(m);
  }

  uint8_t* MapOf(uint64_t buffer, int fd, size_t size) {
    for (size_t i = 0; i < maps_.size(); i++)
      if (maps_[i].buffer == buffer && maps_[i].size == size) {
        Map m = maps_[i];
        maps_.erase(maps_.begin() + static_cast<long>(i));
        maps_.push_back(m);
        return m.at;
      }
    void* p = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) return nullptr;
    if (maps_.size() >= 32) {
      munmap(maps_[0].at, maps_[0].size);
      maps_.erase(maps_.begin());
    }
    maps_.push_back({buffer, static_cast<uint8_t*>(p), size});
    return static_cast<uint8_t*>(p);
  }

  void Render(const nv_msg& m, int fd) {
    nv_msg reply = {};
    reply.type = NV_DONE;
    reply.id = m.id;
    reply.gen = m.gen;
    reply.status = -1;
    Output o;
    bool have = false;
    {
      std::lock_guard<std::mutex> l(m_);
      auto i = outputs_.find(m.id);
      if (i != outputs_.end()) {
        o = i->second;
        outputs_.erase(i);
        have = true;
      }
    }
    if (have) {
      if (!(m.flags & NV_FLAG_DISCARD) && fd >= 0) {
        int64_t t0 = NowUs();
        reply.status = Write(o, m.render, fd);
        reply.done.copy_us = static_cast<int32_t>(NowUs() - t0);
        shown_++;
      }
      AMediaCodec_releaseOutputBuffer(codec_, static_cast<size_t>(o.index), false);
    }
    if (fd >= 0) close(fd);
    Send(reply);
  }

  int Write(const Output& o, const nv_render& r, int fd) {
    const Picture& p = o.picture;
    uint32_t w = static_cast<uint32_t>(p.about.width), h = static_cast<uint32_t>(p.about.height);
    uint32_t cw = (w + 1) / 2, ch = (h + 1) / 2;
    auto fits = [&](uint64_t at, uint64_t stride, uint64_t cols, uint64_t rows) {
      return stride >= cols && stride <= 65536 && at + stride * (rows - 1) + cols <= r.map_size;
    };
    if (r.width != w || r.height != h || r.map_size > (1u << 30) || !fits(r.y, r.y_stride, w, h) ||
        !fits(r.cb, r.c_stride, cw, ch) || !fits(r.cr, r.c_stride, cw, ch)) {
      LOG("%ux%u doesn't fit in a %ux%u buffer", w, h, r.width, r.height);
      return -2;
    }
    size_t size = 0;
    const uint8_t* from = AMediaCodec_getOutputBuffer(codec_, static_cast<size_t>(o.index), &size);
    size_t start = static_cast<size_t>(o.info.offset);
    if (!from || start + p.need > size) {
      LOG("a picture of %zu bytes, %zu needed", size, start + p.need);
      return -3;
    }
    uint8_t* to = MapOf(r.buffer, fd, r.map_size);
    if (!to) return -4;
    from += start;
    struct dma_buf_sync sync = {DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE};
    ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);  // (refused by a memfd: none needed)
    nv_copy(to + r.y, r.y_stride, from + p.at[0], p.stride[0], p.step[0], w, h);
    nv_copy2(to + r.cb, to + r.cr, r.c_stride, from + p.at[1], from + p.at[2], p.stride[1], p.stride[2],
             p.step[1], p.step[2], cw, ch);
    sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE;
    ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
    return 0;
  }

  const int s_;
  std::string name_ = "?";
  AMediaCodec* codec_ = nullptr;
  std::mutex send_;
  std::mutex m_;
  std::condition_variable cv_;
  std::deque<Input> inputs_;
  std::map<uint32_t, Output> outputs_;
  std::map<int64_t, int64_t> sent_;
  uint32_t gen_ = 0, next_id_ = 0;
  bool ending_ = false, flushing_ = false, ended_ = false;
  std::atomic<bool> failed_{false};
  std::atomic<int64_t> shown_{0};
  Gate gate_;
  std::vector<Map> maps_;  // the reading thread's
};

}  // namespace

// Serves ROOT/dev/socket/nvideo; returns only on an error.
int nvideo_run(const char* root) {
  struct sockaddr_un a = {};
  a.sun_family = AF_UNIX;
  if (snprintf(a.sun_path, sizeof(a.sun_path), "%s%s", root, NVIDEO_SOCKET) >=
      static_cast<int>(sizeof(a.sun_path))) {
    LOG("socket path too long");
    return 1;
  }
  int ls = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
  unlink(a.sun_path);
  if (ls < 0 || bind(ls, reinterpret_cast<struct sockaddr*>(&a), sizeof(a)) || listen(ls, 8)) {
    LOG("%s: %s", a.sun_path, strerror(errno));
    if (ls >= 0) close(ls);
    return 1;
  }
  LOG("listening on %s", a.sun_path);
  for (;;) {
    int s = accept4(ls, nullptr, nullptr, SOCK_CLOEXEC);
    if (s < 0) {
      if (errno == EINTR || errno == ECONNABORTED) continue;
      LOG("accept: %s", strerror(errno));
      close(ls);
      return 1;
    }
    std::thread([s] { Session(s).Run(); }).detach();
  }
}

#ifdef NVIDEO_MAIN
int main(int argc, char** argv) { return argc == 2 ? nvideo_run(argv[1]) : 2; }
#endif
