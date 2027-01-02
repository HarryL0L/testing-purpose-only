// Does our libc stay within the seccomp sandbox a program puts itself in? Run on
// real arm64 Linux by sandbox-test.yml (qemu-user has no seccomp), with our linker and
// libc under ANDROID_NATIVE_ROOT.
//
//   sandboxtest          0: nothing outside Chromium's rules was called
//   sandboxtest hidden   installs the filter behind libc's back: must die with
//                        "not allowed: 10" (fgetxattr), which shows the test works
//
// The rules are those of a WebView page's process, by system call number:
// Chromium 145's sandbox/linux/seccomp-bpf-helpers/baseline_policy{,_android}.cc
// (ALLOW runs, DENY returns EPERM, anything else ends the process).
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <linux/android/binder.h>
#include <stddef.h>
#include <stdint.h>
#include <asm/unistd.h>

// bionic's, declared here: the runner has glibc's headers only
typedef unsigned long pthread_t;
extern int* __errno(void);
int printf(const char*, ...);
int snprintf(char*, size_t, const char*, ...);
int setvbuf(void*, char*, int, size_t);
extern void* stdout;
long syscall(long, ...);
int prctl(int, ...);
int fstat(int, void*);
int fstatat(int, const char*, void*, int);
int open(const char*, int, ...);
int close(int);
long read(int, void*, size_t);
long write(int, const void*, size_t);
int access(const char*, int);
int fchown(int, unsigned, unsigned);
int chown(const char*, unsigned, unsigned);
int mkdir(const char*, unsigned);
int ioctl(int, int, ...);
void* mmap(void*, size_t, int, int, int, long);
int memfd_create(const char*, unsigned);
int ftruncate(int, long);
int uname(void*);
unsigned getuid(void);
void* opendir(const char*);
void* readdir(void*);
int closedir(void*);
int pthread_create(pthread_t*, const void*, void* (*)(void*), void*);
int pthread_join(pthread_t, void**);
int sigaction(int, const void*, void*);
int strcmp(const char*, const char*);
void* memset(void*, int, size_t);
void _exit(int) __attribute__((noreturn));

static const short kAllow[] = {
    __NR_brk, __NR_mlock, __NR_munlock, __NR_munmap, __NR_sched_yield, __NR_nanosleep,
    __NR_epoll_create1, __NR_epoll_ctl, __NR_epoll_pwait, __NR_eventfd2, __NR_fstat, __NR_ftruncate,
    __NR_get_robust_list, __NR_futex, __NR_lseek, __NR_ppoll, __NR_pselect6, __NR_read, __NR_readv,
    __NR_pread64, __NR_recvfrom, __NR_recvmsg, __NR_write, __NR_writev, __NR_sendto, __NR_sendmsg,
    __NR_gettimeofday, __NR_clock_gettime, __NR_clock_nanosleep, __NR_exit, __NR_exit_group,
    __NR_wait4, __NR_waitid, __NR_rt_sigaction, __NR_rt_sigprocmask, __NR_rt_sigreturn,
    __NR_rt_sigtimedwait, __NR_sigaltstack, __NR_capget, __NR_getegid, __NR_geteuid, __NR_getgid,
    __NR_getgroups, __NR_getpid, __NR_getppid, __NR_getresgid, __NR_getresuid, __NR_getsid,
    __NR_gettid, __NR_getuid, __NR_restart_syscall, __NR_close, __NR_dup, __NR_dup3, __NR_shutdown,
    __NR_fdatasync, __NR_flock, __NR_fsync, __NR_newfstatat, __NR_fstatfs, __NR_getcpu,
    __NR_getdents64, __NR_getpriority, __NR_membarrier, __NR_mremap, __NR_msync, __NR_openat,
    __NR_pwrite64, __NR_sched_getparam, __NR_sched_getscheduler, __NR_sched_setscheduler,
    __NR_setpriority, __NR_set_tid_address, __NR_getrlimit, __NR_getsockopt, __NR_connect,
    __NR_uname, __NR_clone, __NR_fcntl, __NR_getrandom, __NR_madvise, __NR_mmap, __NR_mprotect,
    __NR_prctl, __NR_socketpair, __NR_mincore, __NR_tgkill, __NR_memfd_create, __NR_socket,
    __NR_pipe2, __NR_ioctl, __NR_rt_tgsigqueueinfo, __NR_process_vm_readv, __NR_getrusage};
static const short kDeny[] = {
    __NR_faccessat, __NR_fchmodat, __NR_fchownat, __NR_linkat, __NR_mkdirat, __NR_mknodat,
    __NR_readlinkat, __NR_renameat, 276 /* renameat2 */, __NR_statfs, 291 /* statx */,
    __NR_symlinkat, __NR_truncate, __NR_unlinkat, __NR_utimensat, __NR_execve, 439 /* faccessat2 */,
    __NR_getcwd, __NR_chdir, __NR_fchdir, __NR_umask, __NR_fallocate, __NR_fchmod, __NR_fchown,
    __NR_accept, __NR_accept4, __NR_bind, __NR_listen, __NR_capset, __NR_setgid, __NR_setgroups,
    __NR_setresgid, __NR_setresuid, __NR_setuid, __NR_set_robust_list, __NR_sendfile,
    __NR_seccomp, __NR_getsockname, __NR_sched_setaffinity, __NR_sched_getaffinity, 435 /* clone3 */,
    293 /* rseq */};

struct ksigaction { int flags; void (*handler)(int, int*, void*); unsigned long mask; void* restorer; };

static void Caught(int sig, int* info, void* context) {
  (void)sig, (void)context;
  char b[64];
  int n = snprintf(b, sizeof(b), "not allowed: %d\n", info[6]);  // si_syscall
  write(1, b, (size_t)n);
  _exit(9);
}

static long Raw(long nr, long a, long b, long c) {
  register long x8 __asm__("x8") = nr;
  register long x0 __asm__("x0") = a;
  register long x1 __asm__("x1") = b;
  register long x2 __asm__("x2") = c;
  __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
  return x0;
}

static int Sandbox(int hidden) {
  static struct sock_filter f[2 * (sizeof(kAllow) + sizeof(kDeny)) / sizeof(short) + 4];
  unsigned n = 0;
  f[n++] = (struct sock_filter)BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr));
  for (size_t i = 0; i < sizeof(kAllow) / sizeof(*kAllow); i++) {
    f[n++] = (struct sock_filter)BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)kAllow[i], 0, 1);
    f[n++] = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
  }
  for (size_t i = 0; i < sizeof(kDeny) / sizeof(*kDeny); i++) {
    f[n++] = (struct sock_filter)BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (unsigned)kDeny[i], 0, 1);
    f[n++] = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | 1 /* EPERM */);
  }
  f[n++] = (struct sock_filter)BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_TRAP);
  struct sock_fprog prog = {(unsigned short)n, f};
  struct ksigaction sa = {4 | 0x40000000 /* SA_SIGINFO | SA_NODEFER */, Caught, 0, 0};
  sigaction(31 /* SIGSYS */, &sa, 0);
  prctl(38 /* PR_SET_NO_NEW_PRIVS */, 1L, 0L, 0L, 0L);
  // TSYNC, as Chromium
  return hidden ? (int)Raw(__NR_seccomp, 1, 1, (long)&prog) : (int)syscall(__NR_seccomp, 1, 1, &prog);
}

static int g_bad;
static void Check(int ok, const char* what) {
  printf("%s %s (errno %d)\n", ok ? "ok  " : "FAIL", what, *__errno());
  g_bad += !ok;
}

static int g_binder;
static void* OtherThread(void* arg) {
  (void)arg;
  struct binder_write_read bwr;
  memset(&bwr, 0, sizeof(bwr));
  unsigned cmd = BC_ENTER_LOOPER;
  bwr.write_size = sizeof(cmd);
  bwr.write_buffer = (uintptr_t)&cmd;
  Check(ioctl(g_binder, (int)BINDER_WRITE_READ, &bwr) == 0 && bwr.write_consumed == sizeof(cmd),
        "binder call from a new thread");
  return 0;
}

int main(int argc, char** argv) {
  setvbuf(stdout, 0, 2, 0);
  char st[256], buf[256];
  // in an app's box too (boxtest.c): a web page's process, which may open the system's only
  const unsigned me = getuid();
  const char *file = me ? "/system/etc/file" : "/data/file", *dir = me ? "/system/etc" : "/data",
             *fresh = me ? "/system/etc/new" : "/data/new";
  g_binder = open("/dev/binder", 02000002 /* O_RDWR | O_CLOEXEC */);
  Check(g_binder >= 0, "binder opened");
  Check(mmap(0, 1 << 16, 1, 2, g_binder, 0) != (void*)-1, "binder mapped");
  if (!me) Check(chown(file, 1234, 1234) == 0 && fstatat(-100, file, st, 0) == 0 &&
            *(unsigned*)(st + 24) == 1234, "recorded owner before the sandbox");

  int r = Sandbox(argc > 1 && !strcmp(argv[1], "hidden"));
  Check(r == 0, "sandbox on");
  Check(access(file, 4) == -1 && *__errno() == 1, "the sandbox denies access()");

  int m = memfd_create("shared", 1);
  Check(m >= 0 && ftruncate(m, 4096) == 0, "shared memory made");
  Check(fstat(m, st) == 0 && *(long*)(st + 48) == 4096, "fstat");
  Check(*(unsigned*)(st + 24) == 0, "its owner");  // (whoever asks: no owner is recorded)
  Check(fstatat(-100, file, st, 0) == 0, "stat of a file");
  Check(fchown(m, 1, 1) == -1 && *__errno() == 1, "fchown refused, not fatal");
  int fd = open(file, 02000000);
  Check(fd >= 0 && read(fd, buf, 5) == 5 && !close(fd), "file read");
  void* d = opendir(dir);
  Check(d && readdir(d) && !closedir(d), "directory read");
  fd = open("/proc/self/status", 02000000);
  Check(fd >= 0 && read(fd, buf, sizeof(buf)) > 0 && !close(fd), "/proc/self/status");
  Check(mkdir(fresh, 0700) == -1 && *__errno() == 1, "mkdir refused, not fatal");
  Check(getuid() == me && uname((char[512]){0}) == 0, "uid and uname");
  pthread_t t;
  Check(pthread_create(&t, 0, OtherThread, 0) == 0 && pthread_join(t, 0) == 0, "a new thread");
  printf("%d wrong\n", g_bad);
  return g_bad != 0;
}

// bionic's crtbegin, without its object file
void __libc_init(void*, void (*)(void), int (*)(int, char**), const void*) __attribute__((noreturn));
__attribute__((used, noreturn)) static void Start(void* args) {
  static const struct { void (**pre)(void), (**init)(void), (**fini)(void); long n[3]; } none;
  __libc_init(args, 0, main, &none);
}
__asm__(".globl _start\n_start: mov x29, #0\n mov x30, #0\n mov x0, sp\n b Start\n");
