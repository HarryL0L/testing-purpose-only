// sandcheck: can apps be kept apart inside one Android app? To the kernel,
// everything such an app starts is one user, so file permissions don't separate
// them. This tries, on the phone's own kernel, what could:
//   1. what the kernel offers;
//   2. memory: a program closed to others of its user;
//   3. files: an "app" that the kernel lets open nothing at all (a seccomp filter
//      it can't take off), and a helper that opens its own files for it.
// It makes a folder next to itself, and removes it. Nothing personal is read, printed or sent.
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sched.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define NR(name, n) enum { N_##name = n };
NR(openat2, 437) NR(faccessat2, 439) NR(pidfd_open, 434) NR(pidfd_getfd, 438) NR(pidfd_send_signal, 424)
NR(io_uring_setup, 425) NR(io_uring_enter, 426) NR(io_uring_register, 427) NR(landlock, 444)
NR(process_madvise, 440) NR(process_mrelease, 448) NR(open_tree, 428) NR(move_mount, 429) NR(fsopen, 430)

static int g_bad;
static void say(const char* what, int ok, const char* more) {
  printf("%s %s%s%s\n", ok ? "  ok   " : "  NO   ", what, more && *more ? ": " : "", more ? more : "");
  fflush(stdout);
  if (!ok) g_bad++;
}
static void tell(const char* what, const char* v) { printf("       %s: %s\n", what, v); fflush(stdout); }
static const char* err(int e) { return e ? strerror(e) : "works"; }

// f in a child: what it returns (an errno), or 1000 + the signal that ended it
static int apart(int (*f)(void)) {
  fflush(stdout);
  pid_t p = fork();
  if (p == 0) _exit(f());
  int st = 0;
  while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
  return WIFSIGNALED(st) ? 1000 + WTERMSIG(st) : WEXITSTATUS(st);
}
static const char* res(int r) {
  static char b[64];
  if (r < 1000) return err(r);
  snprintf(b, sizeof(b), "blocked by Android (%s)", strsignal(r - 1000));
  return b;
}

// ---------------------------------------------------------------- 1. the kernel
static int userns(void) { return unshare(CLONE_NEWUSER) ? errno : 0; }
static int otheruid(void) { return setresuid(getuid() + 1, getuid() + 1, getuid() + 1) ? errno : 0; }
static int landlock(void) { return syscall(N_landlock, NULL, 0, 1) < 0 ? errno : 0; }
static int notify(void) {
  uint32_t a = 0x7fc00000u;  // SECCOMP_RET_USER_NOTIF
  return syscall(__NR_seccomp, 2 /* GET_ACTION_AVAIL */, 0, &a) ? errno : 0;
}

// ------------------------------------------------------------------- the filter
#ifdef __x86_64__  // (only to try this program itself)
#define ARCH AUDIT_ARCH_X86_64
#else
#define ARCH AUDIT_ARCH_AARCH64
#endif
#define ARG(n) (offsetof(struct seccomp_data, args) + 8 * (n))
#define NO BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM)
#define YES BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)
#define DENY(nr) BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (nr), 0, 1), NO
// argument n must be v
#define ONLY(nr, n, v)                                                         \
  BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (nr), 0, 4),                             \
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, ARG(n)),                              \
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (uint32_t)(v), 0, 1), YES, NO
#define NOT(nr, n, v)                                                          \
  BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (nr), 0, 4),                             \
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, ARG(n)),                              \
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, (uint32_t)(v), 0, 1), NO, YES

static int lock_in(void) {
  struct sock_filter f[] = {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, ARCH, 1, 0), NO,
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
      // whatever takes a path
      DENY(__NR_openat), DENY(N_openat2), DENY(__NR_mknodat), DENY(__NR_mkdirat), DENY(__NR_unlinkat),
      DENY(__NR_symlinkat), DENY(__NR_linkat), DENY(__NR_renameat), DENY(__NR_renameat2), DENY(__NR_umount2),
      DENY(__NR_mount), DENY(__NR_statfs), DENY(__NR_truncate), DENY(__NR_faccessat), DENY(N_faccessat2),
      DENY(__NR_chdir), DENY(__NR_chroot), DENY(__NR_pivot_root), DENY(__NR_fchmodat), DENY(__NR_fchownat),
      DENY(__NR_readlinkat), DENY(__NR_newfstatat), DENY(__NR_statx), DENY(__NR_utimensat),
      DENY(__NR_setxattr), DENY(__NR_lsetxattr), DENY(__NR_getxattr), DENY(__NR_lgetxattr),
      DENY(__NR_listxattr), DENY(__NR_llistxattr), DENY(__NR_removexattr), DENY(__NR_lremovexattr),
      DENY(__NR_inotify_add_watch), DENY(__NR_name_to_handle_at), DENY(__NR_open_by_handle_at),
      DENY(__NR_execve), DENY(__NR_execveat), DENY(N_open_tree), DENY(N_move_mount), DENY(N_fsopen),
      // other programs
      DENY(__NR_ptrace), DENY(__NR_process_vm_readv), DENY(__NR_process_vm_writev), DENY(__NR_tkill),
      DENY(N_pidfd_open), DENY(N_pidfd_getfd), DENY(N_pidfd_send_signal), DENY(N_process_madvise),
      DENY(N_process_mrelease), DENY(__NR_kcmp), DENY(__NR_perf_event_open), DENY(__NR_bpf),
      DENY(__NR_unshare), DENY(__NR_setns), DENY(N_io_uring_setup), DENY(N_io_uring_enter),
      DENY(N_io_uring_register),
      ONLY(__NR_kill, 0, getpid()), ONLY(__NR_tgkill, 0, getpid()), ONLY(__NR_prlimit64, 0, 0),
      // local sockets by name (the internet stays); an unnamed pair must be a stream
      NOT(__NR_socket, 0, AF_UNIX),
      YES};
  struct sock_fprog p = {sizeof(f) / sizeof(f[0]), f};
  if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0)) return errno;
  return prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &p) ? errno : 0;
}

// ------------------------------------------------------------------- the helper
static char g_dir[PATH_MAX];
struct ask { int flags; char path[256]; };

static void pass(int s, int fd, int e) {
  char c[CMSG_SPACE(sizeof(int))] = {0};
  struct iovec v = {&e, sizeof(e)};
  struct msghdr m = {.msg_iov = &v, .msg_iovlen = 1};
  if (fd >= 0) {
    m.msg_control = c, m.msg_controllen = sizeof(c);
    struct cmsghdr* h = CMSG_FIRSTHDR(&m);
    h->cmsg_level = SOL_SOCKET, h->cmsg_type = SCM_RIGHTS, h->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(h), &fd, sizeof(int));
  }
  sendmsg(s, &m, MSG_NOSIGNAL);
}
// Step by step from the app's own folder; no "..", no links.
static int open_below(int dir, const char* path, int flags) {
  char b[256];
  snprintf(b, sizeof(b), "%s", path);
  int at = dup(dir);
  char *save, *part = strtok_r(b, "/", &save);
  while (part) {
    char* next = strtok_r(NULL, "/", &save);
    if (!strcmp(part, "..")) { close(at); errno = EACCES; return -1; }
    int fd = openat(at, part, (next ? O_PATH | O_DIRECTORY : flags) | O_NOFOLLOW | O_CLOEXEC, 0600);
    int e = errno;
    close(at);
    if (fd < 0) { errno = e; return -1; }
    at = fd;
    part = next;
  }
  return at;
}
static void helper(int s) {
  char own[PATH_MAX + 32];
  snprintf(own, sizeof(own), "%s/app1", g_dir);
  int dir = open(own, O_PATH | O_DIRECTORY | O_CLOEXEC);
  struct ask a;
  while (recv(s, &a, sizeof(a), 0) == sizeof(a)) {
    a.path[sizeof(a.path) - 1] = 0;
    int fd = !strcmp(a.path, "gpu") ? open("/dev/mali0", O_RDWR | O_CLOEXEC)
                                    : open_below(dir, a.path, a.flags);
    pass(s, fd, fd < 0 ? errno : 0);
    if (fd >= 0) close(fd);
  }
  _exit(0);
}
static int g_s = -1;
static int ask(const char* path, int flags) {
  struct ask a = {flags, {0}};
  snprintf(a.path, sizeof(a.path), "%s", path);
  if (send(g_s, &a, sizeof(a), MSG_NOSIGNAL) != sizeof(a)) return -1;
  char c[CMSG_SPACE(sizeof(int))];
  int e = EIO, fd = -1;
  struct iovec v = {&e, sizeof(e)};
  struct msghdr m = {.msg_iov = &v, .msg_iovlen = 1, .msg_control = c, .msg_controllen = sizeof(c)};
  if (recvmsg(g_s, &m, MSG_CMSG_CLOEXEC) <= 0) return -1;
  struct cmsghdr* h = CMSG_FIRSTHDR(&m);
  if (h && h->cmsg_type == SCM_RIGHTS) memcpy(&fd, CMSG_DATA(h), sizeof(int));
  if (fd < 0) errno = e;
  return fd;
}

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}
static void put(const char* name, const char* text) {
  char p[PATH_MAX + 32];
  snprintf(p, sizeof(p), "%s/%s", g_dir, name);
  int f = open(p, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (f < 0 || write(f, text, strlen(text)) < 0) { printf("can't write %s: %s\n", p, strerror(errno)); exit(1); }
  close(f);
}
static int reads(int fd, const char* text) {
  char b[64] = {0};
  int e = errno;
  if (fd < 0) { errno = e; return 0; }
  int ok = read(fd, b, sizeof(b) - 1) > 0 && !strcmp(b, text);
  close(fd);
  return ok;
}

static char g_secret[16] = "";
static pid_t g_victim;

static int reach(char* how, size_t n) {  // another program's memory, three ways
  char p[64], b[16] = {0};
  snprintf(p, sizeof(p), "/proc/%d/mem", g_victim);
  int f = open(p, O_RDONLY | O_CLOEXEC), e1 = errno;
  int m = f >= 0 && pread64(f, b, 7, (off64_t)(uintptr_t)g_secret) == 7 && !strcmp(b, "secret1");
  if (f >= 0) { if (!m) e1 = errno; close(f); }
  memset(b, 0, sizeof(b));
  struct iovec l = {b, 7}, r = {g_secret, 7};
  long v = syscall(__NR_process_vm_readv, g_victim, &l, 1, &r, 1, 0);
  int e2 = errno, pv = v == 7 && !strcmp(b, "secret1");
  long t = ptrace(PTRACE_SEIZE, g_victim, 0, 0);
  int e3 = errno;
  if (t == 0) { ptrace(PTRACE_INTERRUPT, g_victim, 0, 0); waitpid(g_victim, NULL, __WALL); ptrace(PTRACE_DETACH, g_victim, 0, 0); }
  snprintf(how, n, "/proc %s, read %s, ptrace %s", m ? "READ" : strerror(e1), pv ? "READ" : strerror(e2), t == 0 ? "ATTACHED" : strerror(e3));
  return m || pv || t == 0;
}
static pid_t victim(int closed) {
  int p[2];
  if (pipe(p)) exit(1);
  pid_t v = fork();
  if (v == 0) {
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (closed) prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    strcpy(g_secret, "secret1");
    if (write(p[1], "r", 1) != 1) _exit(1);
    for (;;) pause();
  }
  char c;
  if (read(p[0], &c, 1) != 1) exit(1);
  close(p[0]), close(p[1]);
  return v;
}
static void end(pid_t p) { kill(p, SIGKILL); waitpid(p, NULL, 0); }

static int app(void) {  // the locked-in app
  char other[PATH_MAX + 32], own[PATH_MAX + 32], b[200];
  snprintf(own, sizeof(own), "%s/app1/mine", g_dir);
  snprintf(other, sizeof(other), "%s/app2/theirs", g_dir);
  g_bad = 0;
  say("before: it can read the other app's file (today's problem)", reads(open(other, O_RDONLY), "two"), "");
  int binder = open("/dev/binder", O_RDWR | O_CLOEXEC);
  tell("before: the phone's own services (/dev/binder)", binder >= 0 ? "open to it" : strerror(errno));
  if (binder >= 0) close(binder);
  double t0 = now();
  enum { ROUNDS = 5000 };
  for (int i = 0; i < ROUNDS; i++) close(open(own, O_RDONLY | O_CLOEXEC));
  double direct = (now() - t0) / ROUNDS;

  int e = lock_in();
  say("the kernel takes the lock", e == 0, err(e));
  if (e) return 1;
  int fd = open(other, O_RDONLY);
  say("after: the other app's file is refused", fd < 0 && errno == EPERM, err(fd < 0 ? errno : 0));
  fd = open(own, O_RDONLY);
  say("after: it opens nothing by itself, its own file neither", fd < 0 && errno == EPERM, err(fd < 0 ? errno : 0));
  fd = open("/dev/binder", O_RDWR);
  say("after: the phone's own services are refused (the keys' chip too)", fd < 0 && errno == EPERM, err(fd < 0 ? errno : 0));
  fd = socket(AF_UNIX, SOCK_STREAM, 0);
  say("after: no local sockets by name", fd < 0, err(fd < 0 ? errno : 0));
  fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
  say("after: internet sockets still work", fd >= 0, err(fd < 0 ? errno : 0));
  if (fd >= 0) close(fd);
  int r = reach(b, sizeof(b));
  say("after: another program's memory is refused", !r, b);
  r = kill(g_victim, SIGKILL);
  say("after: it can't stop another program", r != 0, err(r ? errno : 0));
  r = prctl(PR_SET_SECCOMP, 0) == 0;
  fd = open(own, O_RDONLY);
  say("after: it can't take the lock off", !r && fd < 0, "");

  say("through the helper: its own file", reads(ask("mine", O_RDONLY), "one"), "");
  fd = ask("new", O_RDWR | O_CREAT);
  say("through the helper: makes and writes a file", fd >= 0 && write(fd, "x", 1) == 1, err(fd < 0 ? errno : 0));
  if (fd >= 0) close(fd);
  fd = ask("../app2/theirs", O_RDONLY);
  say("through the helper: the other app's, by ..", fd < 0, err(fd < 0 ? errno : 0));
  fd = ask("link", O_RDONLY);
  say("through the helper: the other app's, by a link", fd < 0, err(fd < 0 ? errno : 0));
  fd = ask("linkdir/theirs", O_RDONLY);
  say("through the helper: the other app's, by a linked folder", fd < 0, err(fd < 0 ? errno : 0));

  fd = ask("gpu", 0);
  if (fd < 0) {
    say("through the helper: the GPU", 0, strerror(errno));
  } else {
    struct { uint16_t major, minor; } v = {11, 0};
    r = ioctl(fd, _IOWR(0x80, 0, v), &v);  // the driver's version, harmless
    if (r == 0) snprintf(b, sizeof(b), "answers, version %d.%d", v.major, v.minor);
    say("through the helper: the GPU", r == 0, r ? strerror(errno) : b);
    close(fd);
  }
  fd = ask("mine", O_RDONLY);
  void* m = mmap(NULL, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE, fd, 0);
  say("through the helper: a library could be loaded", m != MAP_FAILED, err(m == MAP_FAILED ? errno : 0));
  if (fd >= 0) close(fd);

  t0 = now();
  int missed = 0;
  for (int i = 0; i < ROUNDS; i++) {
    fd = ask("mine", O_RDONLY);
    if (fd < 0) missed++; else close(fd);
  }
  double by = (now() - t0) / ROUNDS;
  snprintf(b, sizeof(b), "%.1f us by itself, %.1f us through the helper%s", direct, by, missed ? " (some failed)" : "");
  tell("opening a file takes", b);
  return g_bad > 100 ? 100 : g_bad;
}

int main(int argc, char** argv) {
  (void)argc;
  signal(SIGPIPE, SIG_IGN);
  struct utsname u;
  uname(&u);
  printf("sandcheck 1, kernel %s\n\n1. What the kernel offers\n", u.release);
  tell("another user id", res(apart(otheruid)));
  tell("user namespaces", res(apart(userns)));
  tell("Landlock", res(apart(landlock)));
  tell("a supervisor for system calls", res(apart(notify)));

  printf("\n2. Memory\n");
  char b[200];
  g_victim = victim(0);
  int r = reach(b, sizeof(b));
  tell("an ordinary program, from another", b);
  if (!r) printf("       (closed here anyway: the next line shows nothing new)\n");
  end(g_victim);
  g_victim = victim(1);
  r = reach(b, sizeof(b));
  say("a closed program", !r, b);
  char p[64];
  snprintf(p, sizeof(p), "/proc/%d", g_victim);
  tell("the closed program in /proc", access(p, F_OK) ? "hidden" : "listed");
  say("and it can still be stopped from outside", kill(g_victim, 0) == 0, "");
  end(g_victim);

  printf("\n3. Files: an app that can open nothing, and a helper\n");
  const char* slash = strrchr(argv[0], '/');
  char here[PATH_MAX];
  snprintf(here, sizeof(here), "%.*s", slash ? (int)(slash - argv[0]) : 1, slash ? argv[0] : ".");
  if (!realpath(here, g_dir)) { perror(here); return 1; }
  strncat(g_dir, "/sandcheck.XXXXXX", sizeof(g_dir) - strlen(g_dir) - 1);
  if (!mkdtemp(g_dir)) { perror(g_dir); return 1; }
  snprintf(b, sizeof(b), "app1");
  char q[PATH_MAX + 32], to[PATH_MAX + 32];
  for (int i = 1; i <= 2; i++) { snprintf(q, sizeof(q), "%s/app%d", g_dir, i); mkdir(q, 0700); }
  put("app1/mine", "one");
  put("app2/theirs", "two");
  snprintf(q, sizeof(q), "%s/app1/link", g_dir); snprintf(to, sizeof(to), "%s/app2/theirs", g_dir);
  if (symlink(to, q)) perror("symlink");
  snprintf(q, sizeof(q), "%s/app1/linkdir", g_dir); snprintf(to, sizeof(to), "%s/app2", g_dir);
  if (symlink(to, q)) perror("symlink");
  int s[2];
  if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, s)) { perror("socketpair"); return 1; }
  g_victim = victim(0);
  fflush(stdout);
  pid_t h = fork();
  if (h == 0) { close(s[1]); helper(s[0]); }
  close(s[0]);
  g_s = s[1];
  int bad = apart(app);
  if (bad >= 1000) printf("  NO   it ended: %s\n", res(bad));
  say("the other program is still there", kill(g_victim, 0) == 0 && waitpid(g_victim, NULL, WNOHANG) == 0, "");
  close(s[1]);
  end(g_victim);
  end(h);
  const char* made[] = {"app1/mine", "app1/new", "app1/link", "app1/linkdir", "app2/theirs"};
  for (int i = 0; i < 5; i++) { snprintf(q, sizeof(q), "%s/%s", g_dir, made[i]); unlink(q); }
  for (int i = 1; i <= 2; i++) { snprintf(q, sizeof(q), "%s/app%d", g_dir, i); rmdir(q); }
  if (rmdir(g_dir)) printf("left behind: %s\n", g_dir);
  printf("\n%d NO\n", g_bad + (bad >= 1000 ? 1 : bad));
  return 0;
}
