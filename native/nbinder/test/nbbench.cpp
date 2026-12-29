// Host benchmark for nbinder: the cost of a synchronous call between two
// processes while many others sit idle in their thread pools, as in a booted
// Android 17 (about 100 processes, over 1000 binder threads).
//
//   g++ -std=c++17 -O2 -DNB_HOST nbbench.cpp ../../bionic-paths/native_binder.cpp -o nbbench -lpthread
//   ./nbbench /path/to/nbinder [PROCESSES THREADS CALLS]
//
// Prints the mean and 99th percentile round trip, and nbinder's CPU time.

#include <errno.h>
#include <fcntl.h>
#include <linux/android/binder.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <string>
#include <thread>
#include <vector>

int nb_open(const char* device, int flags);
void* nb_mmap(int fd, void* addr, size_t size, int prot, int flags);
int nb_ioctl(int fd, unsigned long request, void* arg);

#define CHECK(c)                                                                      \
  do {                                                                                \
    if (!(c)) {                                                                       \
      fprintf(stderr, "[%d] CHECK failed at %d: %s (errno %d)\n", getpid(), __LINE__, #c, errno); \
      _exit(1);                                                                       \
    }                                                                                 \
  } while (0)

template <typename T>
static void put(std::string& s, const T& v) { s.append(reinterpret_cast<const char*>(&v), sizeof(v)); }

static size_t talk(int fd, const std::string& w, char* r, size_t rsize) {
  struct binder_write_read bwr = {};
  bwr.write_buffer = reinterpret_cast<uintptr_t>(w.data());
  bwr.write_size = w.size();
  bwr.read_buffer = reinterpret_cast<uintptr_t>(r);
  bwr.read_size = rsize;
  CHECK(nb_ioctl(fd, BINDER_WRITE_READ, &bwr) == 0);
  return bwr.read_consumed;
}

static int open_binder() {
  int fd = nb_open("binder", O_CLOEXEC);
  CHECK(fd >= 0);
  uint32_t max = 0;
  CHECK(nb_ioctl(fd, BINDER_SET_MAX_THREADS, &max) == 0);
  CHECK(nb_mmap(fd, nullptr, 1 << 20, PROT_READ, MAP_PRIVATE | MAP_NORESERVE) != MAP_FAILED);
  return fd;
}

static std::string enter() {
  std::string w;
  put<uint32_t>(w, BC_ENTER_LOOPER);
  return w;
}

// Answers every call with 4 bytes.
[[noreturn]] static void server(int ready) {
  int fd = open_binder();
  int zero = 0;
  CHECK(nb_ioctl(fd, BINDER_SET_CONTEXT_MGR, &zero) == 0);
  CHECK(write(ready, "r", 1) == 1);
  std::string w = enter();
  char r[1024];
  static uint32_t answer = 42;
  while (true) {
    size_t n = talk(fd, w, r, sizeof(r));
    w.clear();
    for (size_t pos = 0; pos + 4 <= n;) {
      uint32_t cmd;
      memcpy(&cmd, r + pos, 4);
      if (cmd == BR_TRANSACTION) {
        struct binder_transaction_data tr;
        memcpy(&tr, r + pos + 4, sizeof(tr));
        put<uint32_t>(w, BC_FREE_BUFFER);
        put<binder_uintptr_t>(w, tr.data.ptr.buffer);
        struct binder_transaction_data rt = {};
        rt.data_size = sizeof(answer);
        rt.data.ptr.buffer = reinterpret_cast<uintptr_t>(&answer);
        put<uint32_t>(w, BC_REPLY);
        put(w, rt);
      }
      pos += 4 + _IOC_SIZE(cmd);
    }
  }
}

[[noreturn]] static void idle(int threads, int ready) {
  int fd = open_binder();
  for (int i = 0; i < threads; i++) {
    std::thread([fd] {
      char r[256];
      std::string w = enter();
      while (true) {
        talk(fd, w, r, sizeof(r));
        w.clear();
      }
    }).detach();
  }
  usleep(200000);
  CHECK(write(ready, "r", 1) == 1);
  while (true) pause();
}

static int64_t now() {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static double cpu_ms(pid_t pid) {
  char path[64], buf[1024] = {};
  snprintf(path, sizeof(path), "/proc/%d/stat", pid);
  FILE* f = fopen(path, "r");
  CHECK(f && fgets(buf, sizeof(buf), f));
  fclose(f);
  unsigned long u = 0, s = 0;
  CHECK(sscanf(strrchr(buf, ')') + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &u, &s) == 2);
  return (u + s) * 1000.0 / sysconf(_SC_CLK_TCK);
}

int main(int argc, char** argv) {
  CHECK(argc >= 2);
  int procs = argc > 2 ? atoi(argv[2]) : 100, threads = argc > 3 ? atoi(argv[3]) : 12;
  int calls = argc > 4 ? atoi(argv[4]) : 5000;
  alarm(60);  // a child that failed leaves the pipe silent
  char dir[] = "/tmp/nbbenchXXXXXX";
  CHECK(mkdtemp(dir));
  std::string sock = std::string(dir) + "/s";
  setenv("NBINDER_SOCKET", sock.c_str(), 1);
  int p[2];
  CHECK(pipe(p) == 0);
  std::vector<pid_t> kids;
  auto child = [&](auto fn) {
    pid_t pid = fork();
    if (pid == 0) {
      prctl(PR_SET_PDEATHSIG, SIGKILL);
      fn();
    }
    kids.push_back(pid);
    return pid;
  };
  pid_t daemon = child([&] {
    execl(argv[1], argv[1], "-f", "-s", sock.c_str(), nullptr);
    _exit(127);
  });
  usleep(300000);
  child([&] { server(p[1]); });
  char b;
  CHECK(read(p[0], &b, 1) == 1);
  for (int i = 0; i < procs; i++) child([&] { idle(threads, p[1]); });
  for (int i = 0; i < procs; i++) CHECK(read(p[0], &b, 1) == 1);

  int fd = open_binder();
  char r[1024];
  std::vector<int64_t> t;
  double c0 = cpu_ms(daemon);
  int64_t t0 = now();
  uint32_t arg = 1;
  binder_uintptr_t freed = 0;
  for (int i = 0; i < calls; i++) {
    int64_t s = now();
    std::string w;
    if (freed) {
      put<uint32_t>(w, BC_FREE_BUFFER);
      put(w, freed);
    }
    struct binder_transaction_data tr = {};
    tr.code = 1;
    tr.data_size = sizeof(arg);
    tr.data.ptr.buffer = reinterpret_cast<uintptr_t>(&arg);
    put<uint32_t>(w, BC_TRANSACTION);
    put(w, tr);
    for (bool done = false; !done;) {
      size_t n = talk(fd, w, r, sizeof(r));
      w.clear();
      for (size_t pos = 0; pos + 4 <= n;) {
        uint32_t cmd;
        memcpy(&cmd, r + pos, 4);
        CHECK(cmd != BR_DEAD_REPLY && cmd != BR_FAILED_REPLY);
        if (cmd == BR_REPLY) {
          memcpy(&tr, r + pos + 4, sizeof(tr));
          uint32_t v;
          memcpy(&v, reinterpret_cast<void*>(tr.data.ptr.buffer), 4);
          CHECK(v == 42);
          freed = tr.data.ptr.buffer;
          done = true;
        }
        pos += 4 + _IOC_SIZE(cmd);
      }
    }
    t.push_back(now() - s);
  }
  double wall = (now() - t0) / 1e6, cpu = cpu_ms(daemon) - c0;
  std::sort(t.begin(), t.end());
  printf("%d processes x %d threads: %.1f us per call, p99 %.1f us; nbinder used %.1f us CPU per call\n",
         procs, threads, wall * 1000 / calls, t[t.size() * 99 / 100] / 1000.0, cpu * 1000 / calls);
  for (size_t i = kids.size(); i-- > 0;) kill(kids[i], SIGKILL);  // the daemon last
  while (wait(nullptr) > 0) {
  }
  unlink(sock.c_str());
  rmdir(dir);
}
