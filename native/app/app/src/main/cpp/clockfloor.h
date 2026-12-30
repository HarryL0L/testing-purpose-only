// A floor under the clocks of Android 17's programs.
//
// The phone's scheduler goes by how busy a thread has been. Drawing a frame is
// a few ms of work every 16, handed from thread to thread, so each of them
// looks idle and gets a small core at a low clock, and the frame is late with
// the phone two thirds idle. On a phone's own Android the system raises the
// drawing threads (its power HAL); nobody does that for ours.
//
// sched_setattr(SCHED_FLAG_UTIL_CLAMP_MIN) says "treat this thread as at least
// this busy while it runs". Apps may call it (Android's seccomp allowlist has
// it) and it is inherited by threads and children, so setting it before a
// program starts covers all it becomes. An idle thread costs nothing extra.
#pragma once
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <string>
#include <vector>

namespace clockfloor {

// Of 1024, the biggest core at its highest clock: above what a small core
// has, about half of a big one.
constexpr uint32_t kFloor = 512;

struct Attr {  // struct sched_attr, SCHED_ATTR_SIZE_VER1
  uint32_t size, policy;
  uint64_t flags;
  int32_t nice;
  uint32_t priority;
  uint64_t runtime, deadline, period;
  uint32_t util_min, util_max;
};
static_assert(sizeof(Attr) == 56, "sched_attr");

// The calling thread's floor: 0, or errno.
inline int Set(uint32_t util) {
  Attr a = {};
  a.size = sizeof(a);
  a.flags = 0x08 /*KEEP_POLICY*/ | 0x10 /*KEEP_PARAMS*/ | 0x20 /*UTIL_CLAMP_MIN*/;
  a.nice = getpriority(PRIO_PROCESS, 0);  // checked, though kept
  a.util_min = util;
  return syscall(__NR_sched_setattr, 0, &a, 0) == 0 ? 0 : errno;
}

// Whether Set works here, tried in a child: a seccomp filter that refuses a
// call kills the caller. Once; the answer is kept, and why not in Why().
inline std::string& Why() {
  static std::string why;
  return why;
}
inline bool Works() {
  static bool works = [] {
    pid_t p = fork();
    if (p == 0) {
      signal(SIGSYS, SIG_DFL);
      _exit(Set(kFloor));
    }
    int st = 0;
    while (p > 0 && waitpid(p, &st, 0) < 0) {
      if (errno != EINTR) return false;
    }
    if (p < 0) Why() = "fork failed";
    else if (WIFSIGNALED(st)) Why() = "refused (signal " + std::to_string(WTERMSIG(st)) + ")";
    else if (WEXITSTATUS(st)) Why() = strerror(WEXITSTATUS(st));
    return p > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0;
  }();
  return works;
}

inline bool Apply() { return Works() && Set(kFloor) == 0; }

// What the floor does on this phone: the same short piece of work, once every
// 16 ms like a frame, without the floor and with it. For the Log screen.
// Takes about 1.5 s of a thread of its own (it leaves the floor changed).
inline std::string Measure() {
  if (!Works()) return "clock floor: not available: " + Why();
  std::vector<float> ms[2];
  std::vector<int> cpu[2];
  volatile uint64_t sink = 0;
  for (int block = 0; block < 8; block++) {
    int on = block & 1;
    if (Set(on ? kFloor : 0) != 0) return "clock floor: stopped working";
    for (int i = 0; i < 12; i++) {
      struct timespec nap = {0, 14000000}, a, b;
      nanosleep(&nap, nullptr);
      clock_gettime(CLOCK_MONOTONIC, &a);
      uint64_t x = sink + 1;
      for (int k = 0; k < 1000000; k++) {
        x = x * 6364136223846793005ull + 1442695040888963407ull;
        __asm__ volatile("" : "+r"(x));  // each step waits for the last
      }
      sink = x;
      clock_gettime(CLOCK_MONOTONIC, &b);
      if (i < 2) continue;  // the clock settles
      ms[on].push_back((b.tv_sec - a.tv_sec) * 1e3f + (b.tv_nsec - a.tv_nsec) / 1e6f);
      cpu[on].push_back(sched_getcpu());
    }
  }
  std::string s = "clock floor: a frame-like piece of work takes ";
  for (int on = 0; on < 2; on++) {
    std::sort(ms[on].begin(), ms[on].end());
    std::sort(cpu[on].begin(), cpu[on].end());
    char l[96];
    snprintf(l, sizeof(l), "%s%.1f ms (slowest %.1f, cores %d-%d) %s", on ? ", " : "",
             ms[on][ms[on].size() / 2], ms[on].back(), cpu[on].front(), cpu[on].back(),
             on ? "with it" : "without");
    s += l;
  }
  return s;
}

}  // namespace clockfloor
