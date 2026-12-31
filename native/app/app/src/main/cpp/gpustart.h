// The GPU's speed when something starts to move.
//
// The phone's GPU rests at its lowest clock, and its driver raises it by how
// busy the GPU was over the last while, looked at every 100 ms (ged_dvfs.c,
// ged_notify_sw_vsync.c in realme's kernel source). An app of the phone's own
// is seen sooner: its GL driver reports each frame. Android 17 draws with
// PanVK, which doesn't, so an animation of 300 ms can be half over before the
// GPU is fast: frames got later and later, then recovered.
//
// So for the first half second of a movement the GPU gets a lowest clock, by
// the call the phone's own GL driver has for it, and then the phone decides
// alone again. The clock is the whole phone's: it is always given back, by
// this thread, and once at the start in case the app was ended in between.
//
// Whether it helps is measured: a random half of the movements goes without,
// and gpustart.log has what each gave, for the Log screen.
#pragma once
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <random>
#include <string>
#include <thread>

namespace gpustart {

constexpr int64_t kFloorNs = 500000000, kWatchNs = 700000000;

inline int64_t Now() {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000000000LL + t.tv_nsec;
}

// /proc/ged (ged_bridge_id.h). 0, or errno.
struct Package {
  uint32_t function;
  int32_t size;
  void* in;
  int32_t in_size;
  void* out;
  int32_t out_size;
};
inline int Call(int fd, int id, int32_t arg, void* out, int32_t out_size) {
  uint32_t cmd = (uint32_t)_IOWR('g', id, Package);
  Package p = {cmd, (int32_t)sizeof(p), &arg, (int32_t)sizeof(arg), out, out_size};
  return ioctl(fd, cmd, &p) < 0 ? errno : 0;
}
inline int Floor(int fd, int level) {  // 0: none
  int32_t error = 0;
  int e = Call(fd, 3, level, &error, sizeof(error));
  return e ? e : error ? EIO : 0;
}
inline int Query(int fd, int what) {
  uint64_t v = 0;
  return Call(fd, 5, what, &v, sizeof(v)) ? -1 : (int)v;
}
constexpr int kLoad = 0, kFreq = 5, kSlowest = 7;

struct State {
  std::mutex mu;
  std::condition_variable cv;
  std::string log;    // its file; empty until Android 17 starts
  int64_t start = 0;  // the movement watched now, or 0
  bool floor = false;
  int frames = 0, late = 0;
  float worst = 0;
  long all[2] = {}, missed[2] = {};  // without and with the floor
};
inline State& S() {
  static State* s = new State;  // its thread outlives main's statics
  return *s;
}

inline void Write(const std::string& path, const char* line) {
  struct stat st;
  bool big = stat(path.c_str(), &st) == 0 && st.st_size > 64 * 1024;
  FILE* f = path.empty() ? nullptr : fopen(path.c_str(), big ? "we" : "ae");
  if (!f) return;
  time_t now = time(nullptr);
  struct tm tm;
  localtime_r(&now, &tm);
  fprintf(f, "%02d:%02d:%02d %s\n", tm.tm_hour, tm.tm_min, tm.tm_sec, line);
  fclose(f);
}

inline void Run() {
  State& s = S();
  int fd = open("/proc/ged", O_RDONLY | O_CLOEXEC);
  int error = fd < 0 ? errno : Floor(fd, 0);
  int slowest = fd < 0 ? -1 : Query(fd, kSlowest);  // the table's last
  bool can = !error && slowest > 0;
  char l[320];
  snprintf(l, sizeof(l), "GPU start: %s, %d speeds",
           can ? "available" : error ? strerror(error) : "no answer", slowest + 1);
  std::unique_lock<std::mutex> g(s.mu);
  Write(s.log, l);
  std::minstd_rand coin((unsigned)Now());
  for (;;) {
    s.cv.wait(g, [&] { return s.start != 0; });
    int64_t start = s.start;
    bool floor = s.floor = can && (coin() >> 8 & 1);
    g.unlock();
    if (floor && Floor(fd, slowest * 3 / 4) != 0) can = false;
    // The GPU's clock and load at these moments
    static constexpr int kAt[] = {5, 50, 100, 150, 200, 300, 450, 600};
    std::string seen;
    bool held = floor;
    for (int at : kAt) {
      int64_t until = start + at * 1000000LL;
      if (held && until > start + kFloorNs) {
        Floor(fd, 0);
        held = false;
      }
      int64_t left = until - Now();
      if (left > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(left));
      if (slowest <= 0) continue;
      char v[48];
      snprintf(v, sizeof(v), " %d/%d%%", Query(fd, kFreq) / 1000, Query(fd, kLoad));
      seen += v;
    }
    if (held) Floor(fd, 0);
    int64_t left = start + kWatchNs - Now();
    if (left > 0) std::this_thread::sleep_for(std::chrono::nanoseconds(left));
    g.lock();
    if (s.frames >= 5) {
      s.all[floor] += s.frames;
      s.missed[floor] += s.late;
      snprintf(l, sizeof(l),
               "%s: %d of %d frames late, worst %.0f ms; GPU MHz/load%s; so far late: "
               "%.1f%% of %ld with, %.1f%% of %ld without",
               floor ? "with" : "without", s.late, s.frames, s.worst, seen.c_str(),
               s.all[1] ? 100.0 * s.missed[1] / s.all[1] : 0.0, s.all[1],
               s.all[0] ? 100.0 * s.missed[0] / s.all[0] : 0.0, s.all[0]);
      Write(s.log, l);
    }
    s.start = 0;
  }
}

// Something starts to move: a finger comes down, or frames follow a pause.
inline void Moving() {
  static std::once_flag once;
  std::call_once(once, [] { std::thread(Run).detach(); });
  State& s = S();
  std::lock_guard<std::mutex> g(s.mu);
  if (s.start != 0) return;
  s.frames = s.late = 0;
  s.worst = 0;
  s.start = Now();
  s.cv.notify_one();
}

// The viewer has a frame from Android 17. (A lone one, such as the clock's
// minute, is no movement.)
inline void Frame(int64_t t) {
  static int64_t last = 0, pause = 0;
  if (t - last > 150000000) pause = t;
  else if (pause && last == pause) Moving();
  last = t;
}

// The phone showed a frame at t, the one before at `before`; period: its vsync.
inline void Shown(int64_t t, int64_t before, int64_t period) {
  State& s = S();
  std::lock_guard<std::mutex> g(s.mu);
  if (s.start == 0 || before < s.start || t > s.start + kWatchNs || period <= 0) return;
  s.frames++;
  if (t - before > period * 3 / 2) s.late++;
  s.worst = std::max(s.worst, (t - before) / 1e6f);
}

}  // namespace gpustart
