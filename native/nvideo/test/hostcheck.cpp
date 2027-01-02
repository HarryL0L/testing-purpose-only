// The app's side (nvideo.cpp) with a real phone's MediaCodec: plays c2phone's
// part on Android itself. hostcheck ROOT CODEC FILE OUT [seek]: a video's
// pictures, in the order of their times, as plain 4:2:0 into OUT.
#include <android/sharedmem.h>
#include <fcntl.h>
#include <media/NdkMediaExtractor.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/un.h>

#include <atomic>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../nv_io.h"
#include "../nvideo.h"

int main(int argc, char** argv) {
  if (argc < 5) return 2;
  std::string root = argv[1];
  bool seek = argc > 5;
  for (const char* d : {"", "/dev", "/dev/socket"}) mkdir((root + d).c_str(), 0755);
  std::thread([&] { _exit(100 + nvideo_run(root.c_str())); }).detach();

  AMediaExtractor* x = AMediaExtractor_new();
  int fd = open(argv[3], O_RDONLY);
  struct stat st;
  if (fd < 0 || fstat(fd, &st) || AMediaExtractor_setDataSourceFd(x, fd, 0, st.st_size) != AMEDIA_OK) return 3;
  AMediaFormat* f = AMediaExtractor_getTrackFormat(x, 0);
  const char* mime = "";
  AMediaFormat_getString(f, "mime", &mime);
  AMediaExtractor_selectTrack(x, 0);

  int s = socket(AF_UNIX, SOCK_STREAM, 0);
  sockaddr_un a = {};
  a.sun_family = AF_UNIX;
  snprintf(a.sun_path, sizeof(a.sun_path), "%s" NVIDEO_SOCKET, root.c_str());
  for (int i = 0; connect(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)); i++) {
    if (i == 100) return perror("connect"), 4;
    usleep(20000);
  }
  nv_msg m = {};
  std::string name = std::string(argv[2]) + " " + mime;
  m.type = NV_OPEN;
  m.size = static_cast<uint32_t>(name.size());
  AMediaFormat_getInt32(f, "width", &m.open.width);
  AMediaFormat_getInt32(f, "height", &m.open.height);
  nv_send(s, m, name.data());
  if (!nv_recv(s, &m) || m.type != NV_OPENED || m.status) return fprintf(stderr, "open: %d\n", m.status), 5;

  std::mutex sending;
  std::atomic<uint32_t> gen{0};
  std::map<int64_t, std::vector<uint8_t>> pictures;
  auto input = [&] {
    void* d;
    size_t n;
    bool heads = strstr(mime, "avc") || strstr(mime, "hevc");
    for (const char* k : {"csd-0", "csd-1"}) {
      if (!heads || !AMediaFormat_getBuffer(f, k, &d, &n)) continue;
      nv_msg c = {};
      c.type = NV_INPUT;
      c.size = static_cast<uint32_t>(n);
      c.flags = NV_FLAG_CONFIG;
      std::lock_guard<std::mutex> l(sending);
      nv_send(s, c, d);
    }
    std::vector<uint8_t> b(4 << 20);
    for (int sent = 0;; sent++) {
      if (seek && sent == 40) {
        nv_msg c = {};
        c.type = NV_FLUSH;
        std::lock_guard<std::mutex> l(sending);
        c.gen = ++gen;
        nv_send(s, c);
        AMediaExtractor_seekTo(x, 0, AMEDIAEXTRACTOR_SEEK_CLOSEST_SYNC);
      }
      ssize_t r = AMediaExtractor_readSampleData(x, b.data(), b.size());
      nv_msg c = {};
      c.type = NV_INPUT;
      c.size = r > 0 ? static_cast<uint32_t>(r) : 0;
      c.ts = r > 0 ? AMediaExtractor_getSampleTime(x) : 0;
      c.flags = r > 0 ? 0 : NV_FLAG_EOS;
      {
        std::lock_guard<std::mutex> l(sending);
        nv_send(s, c, b.data());
      }
      if (r <= 0) return;
      AMediaExtractor_advance(x);
    }
  };
  std::thread in(input);
  // (rows further apart than the picture is wide, as nalloc's are)
  size_t size = 0;
  int mem = -1;
  uint8_t* at = nullptr;
  long long us = 0;
  int w = 0, h = 0;
  std::deque<nv_msg> early;  // said to be ready while another was written
  for (;;) {
    if (!early.empty()) {
      m = early.front();
      early.pop_front();
    } else if (!nv_recv(s, &m)) {
      return 9;
    }
    if (m.type == NV_ERROR) return fprintf(stderr, "the decoder gave up (%d)\n", m.status), 6;
    if (m.type != NV_OUTPUT) continue;
    if (m.id) {
      nv_msg r = {}, d;
      w = m.output.width, h = m.output.height;
      uint32_t ys = (static_cast<uint32_t>(w) + 127) & ~127u, cs = ys / 2, ch = (static_cast<uint32_t>(h) + 1) / 2;
      uint32_t ay = ys * static_cast<uint32_t>(h);
      if (!at) {
        size = ay + 2 * cs * ch;
        mem = ASharedMemory_create("picture", size);
        at = static_cast<uint8_t*>(mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, mem, 0));
      }
      r.type = NV_RENDER;
      r.id = m.id;
      r.gen = m.gen;
      r.render = {1, size, 0, ay + cs * ch, ay, ys, cs, static_cast<uint32_t>(w), static_cast<uint32_t>(h)};
      {
        std::lock_guard<std::mutex> l(sending);
        nv_send(s, r, nullptr, mem);
      }
      do {
        if (!nv_recv(s, &d)) return 7;
        if (d.type != NV_DONE) early.push_back(d);
      } while (d.type != NV_DONE);
      if (d.status == 0 && m.gen == gen) {
        us += d.done.copy_us;
        std::vector<uint8_t> p;
        for (uint32_t y = 0; y < static_cast<uint32_t>(h); y++) p.insert(p.end(), at + y * ys, at + y * ys + w);
        for (uint32_t o : {r.render.cb, r.render.cr})
          for (uint32_t y = 0; y < ch; y++) p.insert(p.end(), at + o + y * cs, at + o + y * cs + (w + 1) / 2);
        pictures[m.ts] = std::move(p);
      } else if (d.status < -1) {
        return fprintf(stderr, "not written (%d)\n", d.status), 8;
      }
    }
    if ((m.flags & NV_FLAG_EOS) && m.gen == gen) break;
  }
  in.join();
  FILE* o = fopen(argv[4], "wb");
  for (auto& p : pictures) fwrite(p.second.data(), 1, p.second.size(), o);
  fclose(o);
  printf("%zu pictures of %dx%d, copied in %.2f ms\n", pictures.size(), w, h,
         pictures.empty() ? 0. : us / 1000. / pictures.size());
  fflush(stdout);
  _exit(0);
}
