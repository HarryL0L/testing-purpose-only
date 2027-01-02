// An app in a box (native_nbox.cpp) with Android 17's own libc and linker, on a real
// arm64 kernel (box-test.yml): what zygote does for an app in
// packages.list while the switch is on, then libc's calls and the bare system calls.
#include <asm/unistd.h>
#include <linux/android/binder.h>
#include <stddef.h>

// bionic's, declared here: the runner has glibc's headers only
typedef unsigned long pthread_t;
extern int* __errno(void);
extern char** environ;
int printf(const char*, ...);
int snprintf(char*, size_t, const char*, ...);
int setvbuf(void*, char*, int, size_t);
extern void* stdout;
long syscall(long, ...);
int fstat(int, void*);
int stat(const char*, void*);
int open(const char*, int, ...);
int close(int);
long read(int, void*, size_t);
long write(int, const void*, size_t);
int access(const char*, int);
int mkdir(const char*, unsigned);
int rename(const char*, const char*);
int unlink(const char*);
int symlink(const char*, const char*);
int fchmod(int, unsigned);
int chdir(const char*);
int ioctl(int, int, ...);
int setresuid(unsigned, unsigned, unsigned);
int setresgid(unsigned, unsigned, unsigned);
unsigned getuid(void);
int getpid(void);
int fork(void);
int kill(int, int);
int raise(int);
void abort(void);
int waitpid(int, int*, int);
int execve(const char*, char* const*, char* const*);
void* opendir(const char*);
void* readdir(void*);
int closedir(void*);
void* dlopen(const char*, int);
int pthread_create(pthread_t*, const void*, void* (*)(void*), void*);
int pthread_join(pthread_t, void**);
int strcmp(const char*, const char*);
int strncmp(const char*, const char*, size_t);
char* getenv(const char*);
unsigned sleep(unsigned);
int socketpair(int, int, int, int*);
int getsockopt(int, int, int, void*, unsigned*);
struct iov { void* p; size_t n; };
struct msg { void* name; unsigned namelen; struct iov* v; size_t vn; void* c; size_t cn; int flags; };
long sendmsg(int, const struct msg*, int);
long recvmsg(int, struct msg*, int);
void _exit(int) __attribute__((noreturn));

#define EPERM 1
#define EACCES 13
#define REFUSED 133
#define O_RDWR 2
#define O_CREAT 0100
static int bad, all;
static void is(const char* what, int ok) {
  all++;
  if (!ok) bad++, printf("WRONG %s (error %d)\n", what, *__errno());
}
static int no(long r, int e) { return r == -1 && *__errno() == e; }
static int has(const char* path, const char* text) {
  char b[64];
  int fd = open(path, 0);
  if (fd < 0) return 0;
  long n = read(fd, b, sizeof(b) - 1);
  close(fd);
  b[n > 0 ? n : 0] = 0;
  return strcmp(b, text) == 0;
}
// past libc altogether
static long bare(long nr, long a, long b, long c) {
  register long x8 __asm__("x8") = nr, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c, x3 __asm__("x3") = 0;
  __asm__ volatile("svc 0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory");
  if (x0 < 0) return *__errno() = (int)-x0, -1;
  return x0;
}
static void* thread(void* arg) {
  for (int i = 0; i < 500; i++) if (!has("/data/data/a.one/f", "one")) return arg;
  return 0;
}

// A connection handed over: its first maker is who SO_PEERCRED names.
struct fdmsg { size_t len; int level, type, fd, pad; };
static long give(int s, int fd) {
  char x = 0;
  struct iov v = {&x, 1};
  struct fdmsg c = {20, 1, 1, fd, 0};
  struct msg m = {0, 0, &v, 1, &c, sizeof(c), 0};
  return sendmsg(s, &m, 0);
}
static void who(int s) {  // the outside program
  for (;;) {
    char x;
    struct iov v = {&x, 1};
    struct fdmsg c = {0};
    struct msg m = {0, 0, &v, 1, &c, sizeof(c), 0};
    if (recvmsg(s, &m, 0) <= 0) _exit(0);
    unsigned cred[3] = {0, 7, 7}, n = sizeof(cred);
    getsockopt(c.fd, 1, 17 /* SO_PEERCRED */, cred, &n);
    write(s, &cred[1], 4);
    close(c.fd);
  }
}
static unsigned ask(int s) {
  int p[2];
  unsigned u = 1;
  if (socketpair(1, 5, 0, p) || give(s, p[0]) != 1 || read(s, &u, 4) != 4) return 2;
  close(p[0]), close(p[1]);
  return u;
}

struct dent { unsigned long ino, off; unsigned short len; unsigned char type; char name[256]; };
int openat(int, const char*, int, ...);
int fstatat(int, const char*, void*, int);
static int chromium_looks(void) {
  int p = open("/proc", 040000), f = openat(p, "self/fd/", 040000), n = 0;
  long st[40];
  if (p < 0 || f < 0) return 0;
  void* d = opendir("/proc/self/fd");
  struct dent* e;
  while (d && (e = readdir(d)) != 0) {
    if (e->name[0] == '.') continue;
    if (fstatat(f, e->name, st, 0) != 0) return 0;
    n++;
  }
  if (d) closedir(d);
  close(f), close(p);
  return n > 3;
}
int main(int argc, char** argv) {
  setvbuf(stdout, 0, 2, 0);
  if (argc > 2) {  // a web page's process, then the program named (sandboxtest)
    is("becomes isolated", setresgid(99001, 99001, 99001) == 0 && setresuid(99001, 99001, 99001) == 0);
    is("isolated: an app's file", no(open("/data/data/a.one/f", 0), EACCES));
    if (!bad) execve(argv[2], argv + 2, environ);
    return 1;
  }
  if (argc > 1) {  // started again by the app, in its box
    is("after exec: own file", has("/data/data/a.one/f", "one"));
    is("after exec: another's", no(open("/data/data/a.two/f", 0), EACCES));
    return bad ? 1 : 7;
  }
  int s[2];
  socketpair(1, 5 /* SEQPACKET */, 0, s);
  int other = fork();
  if (other == 0) {
    syscall(__NR_prctl, 1 /* PDEATHSIG */, 9);
    who(s[1]);
  }
  is("outside, root is root", ask(s[0]) == 0);
  is("before: it can", has("/data/data/a.two/f", "two"));
  is("becomes the app", setresgid(10123, 10123, 10123) == 0 && setresuid(10123, 10123, 10123) == 0 && getuid() == 10123);

  char p[200];
  snprintf(p, sizeof(p), "%s/data/data/a.two/f", getenv("ANDROID_NATIVE_ROOT"));
  is("bare open of another's", no(bare(__NR_openat, -100, (long)p, 0), REFUSED));
  is("bare openat2", no(bare(437, -100, (long)p, 0), REFUSED));
  is("bare local socket", no(bare(__NR_socket, 1, 1, 0), REFUSED));
  is("bare kill", no(bare(__NR_kill, other, 9, 0), REFUSED));
  is("bare memory read", no(syscall(__NR_process_vm_readv, other, 0, 0, 0, 0, 0), EPERM));
  is("bare ptrace", no(syscall(__NR_ptrace, 16, other, 0, 0), EPERM));
  is("bare io_uring", syscall(425, 1, 0) == -1);

  int f;
  // zygote's selinux_android_setcontext(), the first thing after setresuid()
  is("its context's check", (f = open("/sys/fs/selinux/context", O_RDWR)) >= 0 && write(f, "u:r:a:s0", 9) == 9 && close(f) == 0 && has("/sys/fs/selinux/context", "old"));
  is("its context", (f = open("/proc/thread-self/attr/current", O_RDWR)) >= 0 && write(f, "u:r:a:s0", 9) == 9 && close(f) == 0);
  is("own file", has("/data/data/a.one/f", "one"));
  // Chromium, before its own filter: its open files, by an open /proc
  is("its open files", chromium_looks());
  is("another's", no(open("/data/data/a.two/f", 0), EACCES));
  is("another's, by ..", no(open("/data/data/a.one/../a.two/f", 0), EACCES));
  is("another's, by a link", symlink("../a.two/f", "/data/data/a.one/l") == 0 && no(open("/data/data/a.one/l", 0), EACCES));
  is("the keys' folder", no(open("/data/misc/keystore/k", 0), EACCES));
  char st[256];
  is("stat", stat("/data/data/a.one/f", st) == 0 && no(stat("/data/data/a.two/f", st), EACCES));
  f = open("/data/data/a.one/n", O_CREAT | O_RDWR, 0600);
  is("makes, fchmod", f >= 0 && write(f, "new", 3) == 3 && fchmod(f, 0640) == 0 && fstat(f, st) == 0);
  close(f);
  is("mkdir, rename, unlink", mkdir("/data/data/a.one/d", 0700) == 0 && rename("/data/data/a.one/n", "/data/data/a.one/d/n") == 0 && has("/data/data/a.one/d/n", "new") && unlink("/data/data/a.one/d/n") == 0);
  is("chdir", chdir("/data/data/a.one/d") == 0 && has("../f", "one"));
  void* d = opendir("/data/data/a.one");
  is("lists its folder", d && readdir(d));
  if (d) closedir(d);
  is("system file, to write", no(open("/system/lib64/libc.so", O_RDWR), EACCES));
  is("loads a library", dlopen("/system/lib64/libm.so", 2) != 0);
  is("/proc/self/maps", (f = open("/proc/self/maps", 0)) >= 0 && read(f, p, 100) == 100 && close(f) == 0);
  snprintf(p, sizeof(p), "/proc/%d/maps", other);
  is("another's /proc", no(open(p, 0), EACCES));
  is("/dev/binder is there", access("/dev/binder", 4) == 0);
  int b = open("/dev/binder", O_RDWR);
  struct binder_version v = {0};
  is("/dev/binder", b >= 0 && ioctl(b, (int)BINDER_VERSION, &v) == 0 && v.protocol_version == 8);
  close(b);
  pthread_t t[4];
  int good = 1;
  for (int i = 0; i < 4; i++) pthread_create(&t[i], 0, thread, (void*)1);
  for (int i = 0; i < 4; i++) { void* r; pthread_join(t[i], &r); good = good && !r; }
  is("threads", good);
  int ws = 0, kid = fork();
  if (kid == 0) _exit(ask(s[0]) == 65534 ? 7 : 1);
  is("the app isn't root outside", ask(s[0]) == 10123);
  is("nor its child, which can't say", waitpid(kid, &ws, 0) == kid && ws == 7 << 8);
  kid = fork();
  if (kid == 0) {
    raise(10);
    _exit(1);
  }
  is("a child signals itself", waitpid(kid, &ws, 0) == kid && ws == 10);
  kid = fork();
  if (kid == 0) abort();
  is("a child aborts", waitpid(kid, &ws, 0) == kid && (ws & 127) == 6);
  kid = fork();
  if (kid == 0) for (;;) sleep(100);
  is("ends a child", kill(kid, 9) == 0 && waitpid(kid, &ws, 0) == kid && ws == 9);
  is("but not another's", no(kill(other, 9), EPERM));
  is("libc's syscall()", (f = (int)syscall(__NR_openat, -100, "/proc/self/stat", 0, 0)) >= 0 && close(f) == 0 && no(syscall(437, -100, "/proc/self/stat", 0, 0), 38));
  kid = fork();
  if (kid == 0) {
    char* a[] = {(char*)"/system/bin/boxtest", (char*)"again", 0};
    execve(a[0], a, environ);
    _exit(1);
  }
  is("a program it starts", waitpid(kid, &ws, 0) == kid && ws == 7 << 8);
  printf("%d checks, %d wrong\n", all, bad);
  return bad != 0;
}
