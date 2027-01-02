/*
 * A computer's stand-in for the phone's MediaCodec (the part of libmediandk that
 * nvideo.cpp uses), on FFmpeg's libavcodec, so that nvideo runs next to an
 * Android 17 in qemu:
 *
 *   NDK=.../sysroot/usr/include
 *   g++ -std=c++17 -O2 -DNVIDEO_MAIN -I.. -Indk ../nvideo.cpp fakecodec.cpp -lavcodec -lavutil -o nvideo
 *   ./nvideo ROOT
 *
 * (ndk/media: links to the NDK's NdkMedia*.h.) It is as awkward as a phone's:
 * rows padded to 64 bytes, lines to 16, NV12 or (FAKE_PLANAR=1) I420, described
 * by "image-data" or (FAKE_PLAIN=1) by numbers only; six input buffers, eight
 * output buffers; output only once the next few frames are in.
 */
#include <media/NdkMediaCodec.h>
#include <media/NdkMediaFormat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <vector>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
}

struct AMediaFormat {
  std::map<std::string, int32_t> ints;
  std::map<std::string, std::string> strings;
  std::vector<uint8_t> image;
  int32_t crop[4];
  bool has_crop = false;
  std::string text;
};

namespace {
struct Out { int64_t ts; std::vector<uint8_t> data; uint32_t flags; AMediaFormat f; bool news; };
struct In { int64_t ts; std::vector<uint8_t> data; uint32_t flags; };
uint32_t Al(uint32_t v, uint32_t a) { return (v + a - 1) / a * a; }
}  // namespace

struct AMediaCodec {
  std::mutex m;
  std::condition_variable cv;
  const AVCodec* codec = nullptr;
  AVCodecContext* ctx = nullptr;
  std::vector<uint8_t> in[6];
  bool in_free[6];
  std::deque<Out> ready;
  std::map<size_t, Out> held;
  size_t next = 0;
  AMediaFormat format;
  int32_t w = 0, h = 0;
  std::vector<uint8_t> partial, headers;
  bool ended = false, failed = false;

  void Open() {
    if (ctx) avcodec_free_context(&ctx);
    ctx = avcodec_alloc_context3(codec);
    ctx->thread_count = 4;
    ctx->thread_type = FF_THREAD_FRAME;
    avcodec_open2(ctx, codec, nullptr);
    for (int i = 0; i < 6; i++) in_free[i] = true;
    ready.clear();
    held.clear();
    partial.clear();
    ended = false;
  }
  void Take() {
    AVFrame* f = av_frame_alloc();
    while (avcodec_receive_frame(ctx, f) == 0) {
      Out o{f->pts, {}, 0, {}, false};
      bool planar = getenv("FAKE_PLANAR"), ten = f->format == AV_PIX_FMT_YUV420P10;
      uint32_t fw = f->width, fh = f->height, b = ten ? 2 : 1;
      uint32_t st = Al(fw, 64) * b, rows = Al(fh, 16), cst = planar ? st / 2 : st;
      o.data.assign(st * rows + cst * rows / 2 * (planar ? 2 : 1), 0xEE);
      auto put = [&](uint8_t* to, const uint8_t* from, uint32_t x, uint32_t step) {
        if (!ten) to[x * step] = from[x];
        else {
          uint16_t v;
          memcpy(&v, from + 2 * x, 2);
          v = static_cast<uint16_t>(v << 6);
          memcpy(to + 2 * x * step, &v, 2);
        }
      };
      for (uint32_t y = 0; y < fh; y++)
        for (uint32_t x = 0; x < fw; x++) put(&o.data[y * st], f->data[0] + y * f->linesize[0], x, 1);
      uint32_t cw = (fw + 1) / 2, ch = (fh + 1) / 2, c1 = st * rows, c2 = planar ? c1 + cst * rows / 2 : c1 + b;
      for (uint32_t y = 0; y < ch; y++)
        for (uint32_t x = 0; x < cw; x++) {
          put(&o.data[c1 + y * cst], f->data[1] + y * f->linesize[1], x, planar ? 1 : 2);
          put(&o.data[c2 + y * cst], f->data[2] + y * f->linesize[2], x, planar ? 1 : 2);
        }
      if (static_cast<int32_t>(fw) != w || static_cast<int32_t>(fh) != h) {
        o.news = true;
        w = fw;
        h = fh;
        AMediaFormat& a = o.f;
        a.ints = {{"width", static_cast<int32_t>(st / b)}, {"height", static_cast<int32_t>(rows)},
                  {"stride", static_cast<int32_t>(st)}, {"slice-height", static_cast<int32_t>(rows)},
                  {"color-format", planar ? 19 : 21}, {"color-range", f->color_range == AVCOL_RANGE_JPEG ? 1 : 2},
                  {"color-standard", f->colorspace == AVCOL_SPC_BT709 ? 1 : 4}, {"color-transfer", 3}};
        a.crop[0] = a.crop[1] = 0;
        a.crop[2] = w - 1;
        a.crop[3] = h - 1;
        a.has_crop = true;
        if (!getenv("FAKE_PLAIN") || ten) {
          uint32_t step = planar ? b : 2 * b;
          uint32_t im[6 + 20] = {1, 3, st / b, rows, ten ? 10u : 8u, b * 8, 0, b, st, 1, 1, c1, step, cst, 2, 2,
                                 c2, step, cst, 2, 2};
          a.image.assign(reinterpret_cast<uint8_t*>(im), reinterpret_cast<uint8_t*>(im) + sizeof(im));
        }
      }
      ready.push_back(std::move(o));
    }
    av_frame_free(&f);
  }
};

extern "C" {
AMediaCodec* AMediaCodec_createCodecByName(const char* name) {
  const char* as = strstr(name, "avc") ? "h264" : strstr(name, "hevc") ? "hevc" : strstr(name, "vp9") ? "vp9"
                   : strstr(name, "av1") ? "libdav1d" : strstr(name, "vp8") ? "vp8" : nullptr;
  const AVCodec* c = as ? avcodec_find_decoder_by_name(as) : nullptr;
  if (!c) return nullptr;
  auto* a = new AMediaCodec;
  a->codec = c;
  return a;
}
media_status_t AMediaCodec_delete(AMediaCodec* c) {
  avcodec_free_context(&c->ctx);
  delete c;
  return AMEDIA_OK;
}
media_status_t AMediaCodec_configure(AMediaCodec* c, const AMediaFormat* f, ANativeWindow*, AMediaCrypto*, uint32_t) {
  if (getenv("FAKE_BUSY")) return AMEDIACODEC_ERROR_INSUFFICIENT_RESOURCE;
  size_t n = f->ints.count("max-input-size") ? f->ints.at("max-input-size") : 1 << 20;
  if (getenv("FAKE_SMALL")) n = 5000;
  for (auto& b : c->in) b.resize(n);
  return AMEDIA_OK;
}
media_status_t AMediaCodec_start(AMediaCodec* c) { c->Open(); return AMEDIA_OK; }
media_status_t AMediaCodec_stop(AMediaCodec*) { return AMEDIA_OK; }
media_status_t AMediaCodec_flush(AMediaCodec* c) {
  std::lock_guard<std::mutex> l(c->m);
  c->Open();
  if (!getenv("FAKE_FORGET")) c->partial = c->headers;  // (a phone's decoder keeps them)
  return AMEDIA_OK;
}
ssize_t AMediaCodec_dequeueInputBuffer(AMediaCodec* c, int64_t us) {
  std::unique_lock<std::mutex> l(c->m);
  auto room = [c] {
    if (c->ready.size() + c->held.size() >= 8) return -1;
    for (int i = 0; i < 6; i++)
      if (c->in_free[i]) return i;
    return -1;
  };
  c->cv.wait_for(l, std::chrono::microseconds(us), [&] { return room() >= 0; });
  int i = room();
  if (i < 0) return AMEDIACODEC_INFO_TRY_AGAIN_LATER;
  c->in_free[i] = false;
  return i;
}
uint8_t* AMediaCodec_getInputBuffer(AMediaCodec* c, size_t i, size_t* n) {
  *n = c->in[i].size();
  return c->in[i].data();
}
media_status_t AMediaCodec_queueInputBuffer(AMediaCodec* c, size_t i, off_t, size_t n, uint64_t ts, uint32_t flags) {
  std::lock_guard<std::mutex> l(c->m);
  if (c->ended) { fprintf(stderr, "fake: input after the end\n"); return AMEDIA_ERROR_INVALID_OPERATION; }
  c->partial.insert(c->partial.end(), c->in[i].begin(), c->in[i].begin() + n);
  c->in_free[i] = true;
  if ((flags & AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG) && !(flags & AMEDIACODEC_BUFFER_FLAG_PARTIAL_FRAME))
    c->headers = c->partial;
  if (!(flags & (AMEDIACODEC_BUFFER_FLAG_PARTIAL_FRAME | AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG))) {
    if (!c->partial.empty()) {
      AVPacket* p = av_packet_alloc();
      av_new_packet(p, static_cast<int>(c->partial.size()));
      memcpy(p->data, c->partial.data(), c->partial.size());
      p->pts = static_cast<int64_t>(ts);
      int r = avcodec_send_packet(c->ctx, p);
      if (r < 0) fprintf(stderr, "fake: a frame refused (%d)\n", r);
      av_packet_free(&p);
      c->partial.clear();
      c->Take();
    }
    if (flags & AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM) {
      c->ended = true;
      avcodec_send_packet(c->ctx, nullptr);
      c->Take();
      c->ready.push_back(Out{0, {}, AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM, {}, false});
    }
  }
  c->cv.notify_all();
  return AMEDIA_OK;
}
ssize_t AMediaCodec_dequeueOutputBuffer(AMediaCodec* c, AMediaCodecBufferInfo* info, int64_t us) {
  std::unique_lock<std::mutex> l(c->m);
  c->cv.wait_for(l, std::chrono::microseconds(us), [&] { return !c->ready.empty(); });
  if (c->ready.empty()) return AMEDIACODEC_INFO_TRY_AGAIN_LATER;
  Out& o = c->ready.front();
  if (o.news) {
    o.news = false;
    c->format = o.f;
    return AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED;
  }
  info->offset = 0;
  info->size = static_cast<int32_t>(o.data.size());
  info->presentationTimeUs = o.ts;
  info->flags = o.flags;
  size_t i = c->next++;
  c->held[i] = std::move(o);
  c->ready.pop_front();
  return static_cast<ssize_t>(i);
}
uint8_t* AMediaCodec_getOutputBuffer(AMediaCodec* c, size_t i, size_t* n) {
  std::lock_guard<std::mutex> l(c->m);
  if (!c->held.count(i)) return nullptr;
  *n = c->held[i].data.size();
  return c->held[i].data.data();
}
media_status_t AMediaCodec_releaseOutputBuffer(AMediaCodec* c, size_t i, bool) {
  std::lock_guard<std::mutex> l(c->m);
  if (!c->held.erase(i)) fprintf(stderr, "fake: a buffer released twice\n");
  c->cv.notify_all();
  return AMEDIA_OK;
}
AMediaFormat* AMediaCodec_getOutputFormat(AMediaCodec* c) {
  std::lock_guard<std::mutex> l(c->m);
  return new AMediaFormat(c->format);
}
AMediaFormat* AMediaFormat_new() { return new AMediaFormat; }
media_status_t AMediaFormat_delete(AMediaFormat* f) { delete f; return AMEDIA_OK; }
const char* AMediaFormat_toString(AMediaFormat* f) {
  f->text.clear();
  for (auto& i : f->ints) f->text += i.first + "=" + std::to_string(i.second) + " ";
  return f->text.c_str();
}
bool AMediaFormat_getInt32(AMediaFormat* f, const char* n, int32_t* v) {
  auto i = f->ints.find(n);
  if (i == f->ints.end()) return false;
  *v = i->second;
  return true;
}
bool AMediaFormat_getBuffer(AMediaFormat* f, const char*, void** d, size_t* n) {
  if (f->image.empty()) return false;
  *d = f->image.data();
  *n = f->image.size();
  return true;
}
bool AMediaFormat_getRect(AMediaFormat* f, const char*, int32_t* l, int32_t* t, int32_t* r, int32_t* b) {
  if (!f->has_crop) return false;
  *l = f->crop[0]; *t = f->crop[1]; *r = f->crop[2]; *b = f->crop[3];
  return true;
}
void AMediaFormat_setInt32(AMediaFormat* f, const char* n, int32_t v) { f->ints[n] = v; }
void AMediaFormat_setString(AMediaFormat* f, const char* n, const char* v) { f->strings[n] = v; }
}
