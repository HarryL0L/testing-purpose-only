// The box of native_nbox.cpp against the kernel's real filter, on the build machine:
//   g++ -std=c++20 -DNBOX_HOST_TEST -I../../nbinder -I.. nboxtest.cpp ../native_nbox.cpp && ./a.out
#include <errno.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <string>

#include "nbinder_proto.h"
#include "native_nbox.h"

static int bad, all;
static std::string R;
static void is(const char* what, bool ok) {
  int e = errno;
  all++;
  if (getenv("V")) printf("%s %s\n", ok ? "ok" : "--", what);
  if (!ok) bad++, printf("WRONG %s (%s)\n", what, strerror(e));
}
static bool no(long r, int e) { return r == -1 && errno == e; }
static const char* P(const std::string& s) { static std::string b[4]; static int i; i = (i + 1) % 4; b[i] = R + s; return b[i].c_str(); }
static void put(const std::string& p, const char* text) {
  int f = open(P(p), O_CREAT | O_WRONLY | O_TRUNC, 0600);
  if (f < 0 || write(f, text, strlen(text)) < 0) perror(p.c_str()), exit(2);
  close(f);
}
static std::string get(int fd) {
  char b[200];
  if (fd < 0) return "-" + std::string(strerror(errno));
  ssize_t n = read(fd, b, sizeof(b));
  nbx_close(fd);
  return std::string(b, n > 0 ? n : 0);
}
static int op(const std::string& p, int flags = O_RDONLY, int mode = 0600) { return nbx_openat(AT_FDCWD, P(p), flags | O_CLOEXEC, mode); }
static void* many(void*) {
  const std::string f = R + "/data/data/a.one/f";
  for (int i = 0; i < 2000; i++) if (get(nbx_openat(AT_FDCWD, f.c_str(), O_RDONLY | O_CLOEXEC, 0)) != "one") return reinterpret_cast<void*>(1);
  return nullptr;
}

// (native_root.cpp's)
static int hop(const char* p, int f) { return nbx_openat(AT_FDCWD, p, f, 0); }
static char g_tty[64];  // one made outside the box
static pid_t g_mate;  // the same app in a box of its own, or so its record says
bool nr_recorded_uid(pid_t pid, uid_t* uid) { *uid = 10123; return pid == g_mate; }

static int app(pid_t other, pid_t mate) {
  setbuf(stdout, nullptr);
  is("an exception: no box", nbx_enter(10127, R.c_str()) == 0 && open(P("/data/data/a.two/f"), O_RDONLY) >= 0);
  // (libc's own, in native_root.cpp, records the new process's ids in a file)
  pthread_atfork(nullptr, nullptr, [] { nbx_close(nbx_openat(AT_FDCWD, "/dev/null", O_RDWR, 0)); });
  const int before = open(P("/data/data/a.two/f"), O_RDONLY);
  is("enters", nbx_enter(10123, R.c_str()) == 1);
  struct stat st;
  // by itself
  is("raw open refused", no(syscall(__NR_openat, AT_FDCWD, P("/data/data/a.one/f"), 0, 0), NBOX_REFUSED));
  is("raw stat refused", no(syscall(__NR_newfstatat, AT_FDCWD, P("/data/data/a.two/f"), &st, 0), NBOX_REFUSED));
  is("local socket refused", no(syscall(__NR_socket, AF_UNIX, SOCK_STREAM, 0), NBOX_REFUSED));
  is("datagram pair refused", [] { int p[2]; return no(socketpair(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0, p), EPERM); }());
  is("internet socket", [] { int s = nbx_socket(AF_INET, SOCK_STREAM, 0); return s >= 0 && nbx_close(s) == 0; }());
  is("kill another", no(nbx_kill(other, 0), EPERM) && no(kill(other, 0), NBOX_REFUSED) && no(nbx_tgkill(other, other, 0), EPERM));
  is("kill everyone", no(nbx_kill(-1, 0), EPERM));
  is("kill what isn't there", no(nbx_kill(4194000, 0), ESRCH));
  is("signal the app's other process", nbx_kill(mate, 0) == 0);
  is("signal itself", kill(getpid(), 0) == 0 && syscall(__NR_tgkill, getpid(), gettid(), 0) == 0);
  is("limits of another", no(syscall(__NR_prlimit64, other, 7, nullptr, nullptr), EPERM));
  is("read another's memory", no(syscall(__NR_process_vm_readv, other, nullptr, 0, nullptr, 0, 0), EPERM));
  is("new filter can't loosen it", [] { prctl(PR_SET_SECCOMP, 0); return no(syscall(__NR_openat, AT_FDCWD, "/", 0, 0), NBOX_REFUSED); }());
  // its own
  is("own file", get(op("/data/data/a.one/f")) == "one");
  is("own, by /data/user/0", get(op("/data/user/0/a.one/f")) == "one");
  is("own, a link inside", get(op("/data/data/a.one/in")) == "one");
  is("own, O_NOFOLLOW on a link", no(op("/data/data/a.one/in", O_RDONLY | O_NOFOLLOW), ELOOP));
  int f = op("/data/data/a.one/new", O_CREAT | O_RDWR | O_EXCL, 0640);
  is("makes a file", f >= 0 && write(f, "new", 3) == 3);
  is("fchmod", nbx_fchmod(f, 0604) == 0 && fstat(f, &st) == 0 && (st.st_mode & 0777) == 0604);
  struct timespec t[2] = {{1000, 0}, {2000, 0}};
  is("futimens", nbx_utimensat(f, nullptr, t, 0) == 0 && fstat(f, &st) == 0 && st.st_mtim.tv_sec == 2000);
  nbx_close(f);
  is("O_EXCL", no(op("/data/data/a.one/new", O_CREAT | O_RDWR | O_EXCL), EEXIST));
  is("append", [] { int a = op("/data/data/a.one/new", O_WRONLY | O_APPEND); bool r = a >= 0 && write(a, "er", 2) == 2; nbx_close(a); return r; }() && get(op("/data/data/a.one/new")) == "newer");
  is("stat", nbx_fstatat64(AT_FDCWD, P("/data/data/a.one/new"), &st, 0) == 0 && st.st_size == 5);
  is("lstat", nbx_fstatat64(AT_FDCWD, P("/data/data/a.one/in"), &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISLNK(st.st_mode));
  is("stat by fd", [&] { int a = op("/data/data/a.one/f"); bool r = nbx_fstatat64(a, "", &st, AT_EMPTY_PATH) == 0 && st.st_size == 3; nbx_close(a); return r; }());
  struct statx sx;
  is("statx", nbx_statx(AT_FDCWD, P("/data/data/a.one/new"), 0, STATX_SIZE, &sx) == 0 && sx.stx_size == 5);
  is("statx of an fd", [&] { int a = op("/data/data/a.one/f"); bool r = nbx_statx(a, "", AT_EMPTY_PATH, STATX_SIZE, &sx) == 0 && sx.stx_size == 3; nbx_close(a); return r; }());
  is("truncate", nbx_truncate(P("/data/data/a.one/new"), 2) == 0 && get(op("/data/data/a.one/new")) == "ne");
  is("chmod", nbx_fchmodat(AT_FDCWD, P("/data/data/a.one/new"), 0600) == 0 && nbx_fstatat64(AT_FDCWD, P("/data/data/a.one/new"), &st, 0) == 0 && (st.st_mode & 0777) == 0600);
  is("mkdir", nbx_mkdirat(AT_FDCWD, P("/data/data/a.one/d"), 0700) == 0);
  is("mkdir again", no(nbx_mkdirat(AT_FDCWD, P("/data/data/a.one/d"), 0700), EEXIST));
  is("mkdir with a slash", nbx_mkdirat(AT_FDCWD, P("/data/data/a.one/d2/"), 0700) == 0 && nbx_unlinkat(AT_FDCWD, P("/data/data/a.one/d2"), AT_REMOVEDIR) == 0);
  is("mkdir on the way", no(nbx_mkdirat(AT_FDCWD, P("/data/data"), 0700), EEXIST));
  is("rename", nbx_renameat2(AT_FDCWD, P("/data/data/a.one/new"), AT_FDCWD, P("/data/data/a.one/d/moved"), 0) == 0 && get(op("/data/data/a.one/d/moved")) == "ne");
  is("hard link", nbx_linkat(AT_FDCWD, P("/data/data/a.one/f"), AT_FDCWD, P("/data/data/a.one/d/hard"), 0) == 0 && get(op("/data/data/a.one/d/hard")) == "one");
  is("symlink, readlink", [] { char b[20]; return nbx_symlinkat("moved", AT_FDCWD, P("/data/data/a.one/d/s")) == 0 && nbx_readlinkat(AT_FDCWD, P("/data/data/a.one/d/s"), b, sizeof(b)) == 5 && !memcmp(b, "moved", 5); }() && get(op("/data/data/a.one/d/s")) == "ne");
  is("readlink cut short", [] { char b[3]; return nbx_readlinkat(AT_FDCWD, P("/data/data/a.one/d/s"), b, 3) == 3; }());
  is("by a folder's fd", [] { int d = op("/data/data/a.one/d", O_RDONLY | O_DIRECTORY); int a = nbx_openat(d, "moved", O_RDONLY, 0); bool r = (fcntl(a, F_GETFD) & FD_CLOEXEC) == 0 && get(a) == "ne" && nbx_unlinkat(d, "s", 0) == 0; nbx_close(d); return r; }());
  is("lists its folder", [] { int d = op("/data/data/a.one/d", O_RDONLY | O_DIRECTORY); char b[1000]; bool r = syscall(__NR_getdents64, d, b, sizeof(b)) > 0; nbx_close(d); return r; }());
  is("chdir, relative", nbx_chdir(P("/data/data/a.one/d")) == 0 && get(nbx_openat(AT_FDCWD, "moved", O_RDONLY, 0)) == "ne" && get(nbx_openat(AT_FDCWD, "../f", O_RDONLY, 0)) == "one");
  is("out by ..", no(nbx_openat(AT_FDCWD, "../../a.two/f", O_RDONLY, 0), EACCES));
  is("xattr", [] { char b[20]; return nbx_setxattr(P("/data/data/a.one/f"), "user.x", "val", 3, 0) == 0 && nbx_getxattr(P("/data/data/a.one/f"), "user.x", b, 20) == 3 && !memcmp(b, "val", 3) && nbx_getxattr(P("/data/data/a.one/f"), "user.x", nullptr, 0) == 3 && nbx_listxattr(P("/data/data/a.one/f"), b, 20) >= 7 && nbx_removexattr(P("/data/data/a.one/f"), "user.x") == 0 && no(nbx_getxattr(P("/data/data/a.one/f"), "user.x", b, 20), ENODATA); }());
  is("fsetxattr", [] { int a = op("/data/data/a.one/f"); bool r = nbx_fsetxattr(a, "user.y", "v", 1, 0) == 0 && nbx_fremovexattr(a, "user.y") == 0; nbx_close(a); return r; }());
  is("statfs", [] { struct statfs s; return nbx_statfs(P("/data/data/a.one"), &s) == 0 && s.f_bsize > 0; }());
  is("watch", [] { int i = inotify_init1(0); return nbx_inotify_add_watch(i, P("/data/data/a.one/d"), IN_CREATE) > 0 && no(nbx_inotify_add_watch(i, P("/data/data/a.two"), IN_CREATE), EACCES); }());
  is("mkfifo", nbx_mknodat(AT_FDCWD, P("/data/data/a.one/d/fifo"), S_IFIFO | 0600, 0) == 0);
  is("device node", no(nbx_mknodat(AT_FDCWD, P("/data/data/a.one/d/dev"), S_IFCHR | 0600, 259), EPERM));
  is("missing", no(op("/data/data/a.one/none"), ENOENT));
  is("access", nbx_faccessat(AT_FDCWD, P("/data/data/a.one/f"), R_OK | W_OK) == 0 && no(nbx_faccessat(AT_FDCWD, P("/data/data/a.one/none"), 0), ENOENT));
  // the system's
  is("system file", get(op("/system/lib/x.so")) == "lib");
  is("system file by a link", get(op("/etc/h")) == "etc");
  is("its new context's check", [] { int a = op("/sys/fs/selinux/context", O_RDWR); bool r = a >= 0 && write(a, "u:r", 4) == 4; nbx_close(a); return r && get(op("/sys/fs/selinux/context")) == "old" && no(op("/sys/fs/selinux/enforce", O_RDWR), EACCES); }());
  is("a property its policy lets it read", get(op("/dev/__properties__/u:object_r:ok_prop:s0")) == "ok" && get(op("/dev/__properties__/u:object_r:last_prop:s0")) == "last" && get(op("/dev/__properties__/property_info")) == "info");
  is("and others", no(op("/dev/__properties__/u:object_r:serialno_prop:s0"), EACCES) && no(op("/dev/__properties__/u:object_r:ok_pro:s0"), EACCES) && no(op("/dev/__properties__/u:object_r:k_prop:s0"), EACCES) && no(op("/dev/__properties__/u:object_r:new_prop:s0"), EACCES) && no(nbx_faccessat(AT_FDCWD, P("/dev/__properties__/u:object_r:serialno_prop:s0"), R_OK), EACCES));
  is("system file, to write", no(op("/system/lib/x.so", O_RDWR), EACCES));
  is("system, O_CREAT alone", no(op("/system/lib/made", O_CREAT | O_RDONLY), EACCES));
  is("system, O_TRUNC alone", no(op("/system/lib/x.so", O_RDONLY | O_TRUNC), EACCES));
  is("system file, unlink", no(nbx_unlinkat(AT_FDCWD, P("/system/lib/x.so"), 0), EACCES));
  is("system file, rename over", no(nbx_renameat2(AT_FDCWD, P("/data/data/a.one/f"), AT_FDCWD, P("/system/lib/x.so"), 0), EACCES));
  is("system file, hard link to it", no(nbx_linkat(AT_FDCWD, P("/system/lib/x.so"), AT_FDCWD, P("/data/data/a.one/x"), 0), EACCES));
  is("system file, chmod by its fd", [] { int a = op("/system/lib/x.so"); bool r = no(nbx_fchmod(a, 0777), EACCES) && no(nbx_fsetxattr(a, "user.z", "1", 1, 0), EACCES) && no(nbx_utimensat(a, nullptr, nullptr, 0), EACCES) && no(fchown(a, 1, 1), NBOX_REFUSED); nbx_close(a); return r; }());
  is("system file, more rights by /proc/self/fd", [] { int a = op("/system/lib/x.so"); char p[40]; snprintf(p, 40, "/proc/self/fd/%d", a); bool r = no(nbx_openat(AT_FDCWD, p, O_RDWR, 0), EACCES) && get(nbx_openat(AT_FDCWD, p, O_RDONLY, 0)) == "lib"; nbx_close(a); return r; }());
  is("system file, by O_PATH", [] { int a = op("/system/lib/x.so", O_PATH); char p[40]; snprintf(p, 40, "/proc/self/fd/%d", a); bool r = a >= 0 && no(nbx_openat(AT_FDCWD, p, O_RDWR, 0), EACCES); nbx_close(a); return r; }());
  // others'
  for (const char* p : {"/data/data/a.two/f", "/data/user/0/a.two/f", "/data/data/a.one/out", "/data/data/a.one/outdir/f", "/data/data/a.one/../a.two/f", "/data/data/a.one.more/f", "/data/data/a.on/f", "/data/system/secret", "/data/data/a.one/abs", "/data/misc/nbox/apps", "/dev/socket/zygote"}) {
    std::string w = p;
    is(("read " + w).c_str(), no(op(p), EACCES));
    is(("write " + w).c_str(), no(op(p, O_WRONLY), EACCES));
    is(("stat " + w).c_str(), no(nbx_fstatat64(AT_FDCWD, P(w), &st, 0), EACCES));
    is(("truncate " + w).c_str(), no(nbx_truncate(P(w), 0), EACCES));
    is(("chmod " + w).c_str(), no(nbx_fchmodat(AT_FDCWD, P(w), 0777), EACCES));
    is(("utimens " + w).c_str(), no(nbx_utimensat(AT_FDCWD, P(w), nullptr, 0), EACCES));
    is(("xattr " + w).c_str(), no(nbx_setxattr(P(w), "user.a", "1", 1, 0), EACCES));
    is(("access " + w).c_str(), no(nbx_faccessat(AT_FDCWD, P(w), F_OK), EACCES));
  }
  is("another's, missing: the same answer", no(op("/data/data/a.two/none"), EACCES));
  is("another's folder, unlink in it", no(nbx_unlinkat(AT_FDCWD, P("/data/data/a.two/f"), 0), EACCES));
  is("rename into another's", no(nbx_renameat2(AT_FDCWD, P("/data/data/a.one/f"), AT_FDCWD, P("/data/data/a.two/g"), 0), EACCES));
  is("rename from another's", no(nbx_renameat2(AT_FDCWD, P("/data/data/a.two/f"), AT_FDCWD, P("/data/data/a.one/g"), 0), EACCES));
  is("a new link out of the box, followed", nbx_symlinkat(P("/data/data/a.two/f"), AT_FDCWD, P("/data/data/a.one/trap")) == 0 && no(op("/data/data/a.one/trap"), EACCES) && no(op("/data/data/a.one/trap", O_CREAT | O_WRONLY), EACCES));
  is("a link to the helper's own fds", nbx_symlinkat("/proc/self/fd", AT_FDCWD, P("/data/data/a.one/self")) == 0 && no(op("/data/data/a.one/self/3"), EACCES));
  is("links in a circle", nbx_symlinkat("loop", AT_FDCWD, P("/data/data/a.one/loop")) == 0 && no(op("/data/data/a.one/loop"), ELOOP));
  is("packages aren't listed", no(op("/data/data", O_RDONLY | O_DIRECTORY), EACCES));
  is("but the way is there", nbx_fstatat64(AT_FDCWD, P("/data/data"), &st, 0) == 0);
  is("outside the root", no(nbx_openat(AT_FDCWD, "/etc/passwd", O_RDONLY, 0), EACCES) && no(nbx_openat(AT_FDCWD, (R + "/../outside").c_str(), O_RDONLY, 0), EACCES));
  is("outside, by /proc/self/root", no(nbx_openat(AT_FDCWD, "/proc/self/root/etc/passwd", O_RDONLY, 0), EACCES));
  // /proc and devices
  is("its own /proc/self", [] { std::string s = get(nbx_openat(AT_FDCWD, "/proc/self/stat", O_RDONLY, 0)); return atoi(s.c_str()) == getpid(); }());
  is("\"self\" in an open /proc", [] {
    int p = nbx_openat(AT_FDCWD, "/proc", O_RDONLY | O_DIRECTORY, 0), f = nbx_openat(p, "self/fd/", O_RDONLY | O_DIRECTORY, 0);
    return p >= 0 && f >= 0 && atoi(get(nbx_openat(p, "self/stat", O_RDONLY, 0)).c_str()) == getpid() && get(nbx_openat(p, "thread-self/comm", O_RDONLY, 0)).size() > 1;
  }());
  is("looks at all it has open, what it had before too", [&] {
    int f = nbx_openat(AT_FDCWD, "/proc/self/fd", O_RDONLY | O_DIRECTORY, 0), n = 0;
    for (int i = 0; i < 1024; i++) {
      char b[12];
      struct stat s, r;
      snprintf(b, sizeof(b), "%d", i);
      if (fstat(i, &r) != 0) continue;
      if (nbx_fstatat64(f, b, &s, 0) != 0 || s.st_ino != r.st_ino) return false;
      n++;
    }
    char b[40];
    snprintf(b, sizeof(b), "/proc/self/fd/%d", before);
    return n > 4 && before >= 0 && no(nbx_openat(AT_FDCWD, b, O_RDWR, 0), EACCES);
  }());
  is("/proc/thread-self", get(nbx_openat(AT_FDCWD, "/proc/thread-self/comm", O_RDONLY, 0)).size() > 1);
  char pp[64];
  snprintf(pp, sizeof(pp), "/proc/%d/stat", other);
  is("another's /proc", no(nbx_openat(AT_FDCWD, pp, O_RDONLY, 0), EACCES));
  snprintf(pp, sizeof(pp), "/proc/%d/mem", other);
  is("another's memory", no(nbx_openat(AT_FDCWD, pp, O_RDWR, 0), EACCES));
  snprintf(pp, sizeof(pp), "/proc/%d/root/etc/passwd", getpid());
  is("its root, by number", no(nbx_openat(AT_FDCWD, pp, O_RDONLY, 0), EACCES));
  is("/proc/meminfo", get(nbx_openat(AT_FDCWD, "/proc/meminfo", O_RDONLY, 0)).size() > 10);
  is("a pipe's /proc/self/fd", [] { int p[2]; char b[40], l[40]; if (pipe(p)) return false; snprintf(b, 40, "/proc/self/fd/%d", p[0]); return nbx_readlinkat(AT_FDCWD, b, l, 40) > 5 && !memcmp(l, "pipe:", 5); }());
  is("memory opened again", [] { int m = memfd_create("m", 0); char b[40]; if (write(m, "mem", 3) != 3) return false; snprintf(b, 40, "/proc/self/fd/%d", m); return get(nbx_openat(AT_FDCWD, b, O_RDONLY, 0)) == "mem"; }());
  is("/dev/null", [] { int a = nbx_openat(AT_FDCWD, "/dev/null", O_RDWR, 0); return a >= 0 && write(a, "x", 1) == 1 && nbx_close(a) == 0; }());
  is("other devices", no(nbx_openat(AT_FDCWD, "/dev/kmsg", O_RDWR, 0), EACCES) && no(nbx_openat(AT_FDCWD, "/dev/binder", O_RDWR, 0), EACCES));
  // sockets
  auto un = [](const std::string& p) { struct sockaddr_un a = {}; a.sun_family = AF_UNIX; strcpy(a.sun_path, P(p)); return a; };
  auto con = [&](const std::string& p, int type = SOCK_STREAM) { struct sockaddr_un a = un(p); int s = nbx_socket(AF_UNIX, type | SOCK_CLOEXEC, 0); if (nbx_connect(s, reinterpret_cast<struct sockaddr*>(&a), sizeof(a)) == 0) return s; int e = errno; nbx_close(s); errno = e; return -1; };
  int b = con("/dev/socket/nbinder");
  char buf[100] = {};
  is("nbinder gets who it is first", b >= 0 && write(b, "hi", 2) == 2 && read(b, buf, 100) > 0 && atoi(buf) == getpid() && strstr(buf, " 10123 u:r:app_29:s0:c123,c256,c512,c768 hi"));
  is("nbinder is there", nbx_faccessat(AT_FDCWD, P("/dev/socket/nbinder"), R_OK | W_OK) == 0 && no(op("/dev/socket/nbinder", O_RDWR), EACCES) && no(nbx_unlinkat(AT_FDCWD, P("/dev/socket/nbinder"), 0), EACCES));
  is("zygote's socket", no(con("/dev/socket/zygote"), EACCES));
  is("property service", no(con("/dev/socket/property_service"), EACCES));
  is("another app's socket", no(con("/data/data/a.two/sock"), EACCES));
  int l = con("/dev/socket/logdw", SOCK_DGRAM);
  is("the log", l >= 0 && write(l, "logged", 6) == 6);
  usleep(200000);
  is("the log arrived", get(op("/data/data/a.one/logseen")) == std::string(NBOX_LOG_MAGIC) + std::to_string(getpid()) + "logged");
  auto abs = [](const char* n, bool bind, int* out = nullptr) { struct sockaddr_un a = {}; a.sun_family = AF_UNIX; strcpy(a.sun_path + 1, n); int s = nbx_socket(AF_UNIX, SOCK_STREAM, 0); socklen_t l = 3 + strlen(n); if (out) *out = s; return bind ? nbx_bind(s, reinterpret_cast<struct sockaddr*>(&a), l) : nbx_connect(s, reinterpret_cast<struct sockaddr*>(&a), l); };
  is("abstract name: another's", no(abs("nboxtest.other", false), ECONNREFUSED) && no(abs("nboxtest.none", false), ECONNREFUSED));
  is("abstract name: its own", [&] { int s, c; char b[2]; if (abs("nboxtest.own", true, &s) || listen(s, 1) || abs("nboxtest.own", false, &c) || write(c, "x", 1) != 1) return false; int k = accept(s, nullptr, nullptr); return read(k, b, 1) == 1 && b[0] == 'x'; }());
  is("abstract name: native mode's", no(abs("nphone", true), EADDRINUSE));
  struct sockaddr_un own = un("/data/data/a.one/sock");
  int srv = nbx_socket(AF_UNIX, SOCK_STREAM, 0);
  is("its own socket: bind, listen, connect", nbx_bind(srv, reinterpret_cast<struct sockaddr*>(&own), sizeof(own)) == 0 && listen(srv, 1) == 0 && con("/data/data/a.one/sock") >= 0);
  // the rest
  is("its helper's fd stays", no(nbx_close(NBOX_FD), EBADF) && get(op("/data/data/a.one/f")) == "one");
  pthread_t th[8];
  bool good = true;
  for (auto& x : th) pthread_create(&x, nullptr, many, nullptr);
  for (auto& x : th) { void* r; pthread_join(x, &r); good = good && !r; }
  is("eight threads at once", good);
  is("no fds left open", [] { for (int i = 0; i < 2000; i++) if (op("/data/data/a.two/f") != -1) return false; int a = op("/data/data/a.one/f"); bool r = a >= 0 && a < 60; nbx_close(a); return r; }());
  pid_t kid = fork();
  if (kid == 0) _exit(get(op("/data/data/a.one/f")) == "one" && op("/data/data/a.two/f") == -1 ? 7 : 1);
  int ws;
  is("ends what it started, and its group", [] {
    int ws, k = fork();
    if (k == 0) for (;;) pause();
    if (nbx_kill(k, SIGTERM) || waitpid(k, &ws, 0) != k || !WIFSIGNALED(ws) || WTERMSIG(ws) != SIGTERM) return false;
    k = fork();
    if (k == 0) { setpgid(0, 0); for (;;) pause(); }
    setpgid(k, k);
    return nbx_kill(-k, SIGKILL) == 0 && waitpid(k, &ws, 0) == k && WIFSIGNALED(ws);
  }());
  is("a child signals itself", [] { int ws, k = fork(); if (k == 0) { nbx_kill(getpid(), SIGUSR1); _exit(0); } return waitpid(k, &ws, 0) == k && WIFSIGNALED(ws) && WTERMSIG(ws) == SIGUSR1; }());
  is("a child signals itself by the bare call", [] { int ws, k = fork(); if (k == 0) { long a[6] = {getpid(), getpid(), SIGUSR1, 0}; nbx_syscall(__NR_rt_tgsigqueueinfo, a); _exit(0); } return waitpid(k, &ws, 0) == k && WIFSIGNALED(ws) && WTERMSIG(ws) == SIGUSR1; }());
  is("a terminal is its session's", [] {
    int m = hop("/dev/ptmx", O_RDWR | O_NOCTTY), ws, no_lock = 0;
    char* s = m < 0 ? nullptr : ptsname(m);
    if (!s || ioctl(m, TIOCSPTLCK, &no_lock)) return false;
    int k = fork();
    if (k == 0) {
      if (hop("/dev/tty", O_RDWR) >= 0 || errno != ENXIO) _exit(1);
      setsid();
      int t = hop(s, O_RDWR), own;
      if (t < 0 || tcsetpgrp(t, getpid())) _exit(2);
      own = hop("/dev/tty", O_RDWR);
      _exit(own >= 0 && tcgetpgrp(own) == getpid() ? 7 : 3);
    }
    waitpid(k, &ws, 0);
    return WEXITSTATUS(ws) == 7;
  }());
  is("not another's terminal", g_tty[0] && no(hop(g_tty, O_RDWR), EACCES));
  is("another's group", no(nbx_kill(-getpgid(other), 0), ESRCH));
  is("reads its own memory safely", [] { int x = 5, y = 0; struct iovec a = {&y, 4}, b = {&x, 4}; return syscall(__NR_process_vm_readv, getpid(), &a, 1, &b, 1, 0) == 4 && y == 5; }());
  is("a pipe by name, its two ends", [] {
    if (nbx_mknodat(AT_FDCWD, P("/data/data/a.one/q"), S_IFIFO | 0600, 0)) return false;
    int ws, k = fork();
    if (k == 0) { int w = op("/data/data/a.one/q", O_WRONLY); _exit(w >= 0 && write(w, "through", 7) == 7 ? 7 : 1); }
    bool good = get(op("/data/data/a.one/q")) == "through";
    return waitpid(k, &ws, 0) == k && WEXITSTATUS(ws) == 7 && good;
  }());
  // files all share
  is("shared: makes, reads", [] { int a = op("/storage/emulated/0/Download/n", O_CREAT | O_RDWR); bool r = a >= 0; nbx_close(a); return r && get(op("/sdcard/Download/f")) == "dl" && nbx_unlinkat(AT_FDCWD, P("/sdcard/Download/n"), 0) == 0; }());
  is("shared: lists", nbx_close(op("/storage/emulated/0", O_RDONLY | O_DIRECTORY)) == 0);
  is("shared: its own", nbx_mkdirat(AT_FDCWD, P("/storage/emulated/0/Android/data/a.one"), 0700) == 0);
  is("shared: another's own", no(op("/storage/emulated/0/Android/data/a.two/f"), EACCES) && no(op("/storage/emulated/0/Android/data", O_RDONLY | O_DIRECTORY), EACCES));
  is("shared: not the whole", no(nbx_renameat2(AT_FDCWD, P("/storage/emulated/0/Android"), AT_FDCWD, P("/storage/emulated/0/x"), 0), EACCES) && no(nbx_unlinkat(AT_FDCWD, P("/storage/emulated/0"), AT_REMOVEDIR), EACCES));
  is("another user's", no(op("/storage/emulated/10/f"), EACCES));
  is("Play services' modules", get(op("/data/user_de/0/com.google.android.gms/app_chimera/m")) == "mod" && no(op("/data/user_de/0/com.google.android.gms/app_chimera/m", O_RDWR), EACCES) && no(op("/data/user_de/0/com.google.android.gms/f"), EACCES));
  is("the second package of its uid", get(op("/data/data/a.shared/f")) == "sh");
  is("what was refused is on record, and not for the app", no(op("/data/misc/nbox/refused"), EACCES));
  is("bare calls by number", [] { char b[40]; long a[6] = {AT_FDCWD, reinterpret_cast<long>(P("/data/data/a.one/f")), 0, 0}, l[6] = {AT_FDCWD, reinterpret_cast<long>("/proc/self/exe"), reinterpret_cast<long>(b), 40}; return get(static_cast<int>(nbx_syscall(__NR_openat, a))) == "one" && nbx_syscall(__NR_readlinkat, l) > 3 && no(nbx_syscall(437, a), ENOSYS); }());
  is("a child is in it too", waitpid(kid, &ws, 0) == kid && WEXITSTATUS(ws) == 7);
  is("no other child", waitpid(-1, &ws, WNOHANG) == -1 && errno == ECHILD);
  // lies to the helper
  auto raw = [](const void* p, size_t n, bool fd) { struct iovec v = {const_cast<void*>(p), n}; struct msghdr m = {}; m.msg_iov = &v, m.msg_iovlen = 1; alignas(8) char c[CMSG_SPACE(4)] = {}; int s[2]; if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, s)) return; if (fd) { m.msg_control = c, m.msg_controllen = sizeof(c); auto* h = CMSG_FIRSTHDR(&m); h->cmsg_level = SOL_SOCKET, h->cmsg_type = SCM_RIGHTS, h->cmsg_len = CMSG_LEN(4); memcpy(CMSG_DATA(h), &s[1], 4); } sendmsg(NBOX_FD, &m, 0); close(s[0]), close(s[1]); };
  srand(1);
  for (int i = 0; i < 20000; i++) { unsigned char j[300]; for (auto& x : j) x = rand(); if (i % 2) { memset(j, 0, 56); j[0] = rand() % 25; j[12] = rand() % 80, j[16] = rand() % 80, j[20] = rand() % 80; } raw(j, rand() % sizeof(j) + 1, i % 7); }
  is("nonsense doesn't end it", get(op("/data/data/a.one/f")) == "one");
  struct timespec a0, a1;
  clock_gettime(CLOCK_MONOTONIC, &a0);
  for (int i = 0; i < 5000; i++) nbx_close(op("/data/data/a.one/f"));
  clock_gettime(CLOCK_MONOTONIC, &a1);
  printf("opening a file: %.1f us\n", ((a1.tv_sec - a0.tv_sec) * 1e9 + a1.tv_nsec - a0.tv_nsec) / 5e6);
  printf("%d checks, %d wrong\n", all, bad);
  return bad != 0;
}

static int listen_at(const std::string& p, int type) {
  struct sockaddr_un a = {};
  a.sun_family = AF_UNIX;
  strcpy(a.sun_path, P(p));
  int s = socket(AF_UNIX, type, 0);
  if (bind(s, reinterpret_cast<struct sockaddr*>(&a), sizeof(a)) || (type == SOCK_STREAM && listen(s, 5))) perror(p.c_str()), exit(2);
  return s;
}
int main() {
  char t[] = "/tmp/nboxtest.XXXXXX";
  std::string base = mkdtemp(t);
  R = base + "/root";
  for (const char* d : {"", "/data", "/data/data", "/data/data/a.one", "/data/data/a.two", "/data/data/a.one.more", "/data/data/a.on", "/data/user", "/data/misc", "/data/misc/nbox", "/data/system", "/sys", "/sys/fs", "/sys/fs/selinux", "/system", "/system/lib", "/system/etc", "/dev", "/dev/socket", "/dev/__properties__", "/data/data/a.shared", "/data/data/a.priv", "/storage", "/storage/emulated", "/storage/emulated/0", "/storage/emulated/10", "/storage/emulated/0/Download", "/storage/emulated/0/Android", "/storage/emulated/0/Android/data", "/storage/emulated/0/Android/data/a.two", "/data/user_de", "/data/user_de/0", "/data/user_de/0/com.google.android.gms", "/data/user_de/0/com.google.android.gms/app_chimera"}) mkdir(P(d), 0700);
  put("/data/data/a.one/f", "one"), put("/data/data/a.two/f", "two"), put("/data/data/a.one.more/f", "x"), put("/data/data/a.on/f", "x");
  put("/data/system/secret", "s"), put("/system/lib/x.so", "lib"), put("/sys/fs/selinux/context", "old"), put("/sys/fs/selinux/enforce", "0"), put("/system/etc/h", "etc"), put("/../outside", "o");
  put("/data/data/a.shared/f", "sh"), put("/storage/emulated/0/Download/f", "dl"), put("/storage/emulated/10/f", "x"), put("/storage/emulated/0/Android/data/a.two/f", "x");
  put("/data/user_de/0/com.google.android.gms/app_chimera/m", "mod"), put("/data/user_de/0/com.google.android.gms/f", "x");
  put("/data/system/packages.list", ("a.long 10001 0 /data/user/0/a.long default:targetSdkVersion=30 " + std::string(9000, '1') + " 0\n"
      "a.one 10123 0 /data/user/0/a.one default:targetSdkVersion=30 none 0 1 1 @null\n"
      "a.shared 10123 0 /data/user/0/a.shared default:targetSdkVersion=30 none 0 1 1 @null\n"
      "a.priv 10124 0 /data/user/0/a.priv default:privapp:targetSdkVersion=30 none 0 1 1 @null\n"
      "a.plat 10125 0 /data/user/0/a.plat platform:targetSdkVersion=30 none 0 1 1 @null\n"
      "a.mixed 10126 0 /data/user/0/a.mixed default:targetSdkVersion=30 none 0 1 1 @null\n"
      "a.mixed2 10126 0 /data/user/0/a.mixed2 default:privapp:targetSdkVersion=30 none 0 1 1 @null\n"
      "a.out 10127 0 /data/user/0/a.out default:targetSdkVersion=30 none 0 1 1 @null\n"
      "a.last 10128 0 /data/user/0/a.last default:targetSdkVersion=30 none 0 1 1 @null\n").c_str());
  put("/data/misc/nbox/except", "a.out\na.las\n");
  for (const char* n : {"ok", "last", "serialno", "ok_pro", "k", "new"}) put(std::string("/dev/__properties__/u:object_r:") + n + (strcmp(n, "ok_pro") ? "_prop:s0" : ":s0"), n);
  put("/dev/__properties__/property_info", "info");
  const char* rules = "isolated isolated_app\nsdk 34 app_new\nsdk 29 app_29\nsdk 0 app_old\napp_new find a_service\napp_29 read ok_prop\napp_new read new_prop\nisolated_app read new_prop\napp_29 read last_prop\n";
  put("/data/misc/nbox/policy", rules);
  auto enters = [](uid_t u) { int st, p = fork(); if (p == 0) _exit(nbx_enter(u, R.c_str()) + 1); waitpid(p, &st, 0); return WEXITSTATUS(st) - 1; };
  is("switched off: nobody", enters(10123) == 0 && enters(99001) == 0);
  put("/data/misc/nbox/on", "");
  is("switched on: apps", enters(10123) == 1 && enters(10128) == 1 && enters(99001) == 1);
  is("not Android's own, nor the exceptions", enters(1000) == 0 && enters(10124) == 0 && enters(10125) == 0 && enters(10126) == 0 && enters(10127) == 0);
  is("an app not in Android's list doesn't start", enters(10999) == -1);
  {
    int st, p = fork();
    if (p == 0) _exit(enters(10777) == 1 ? 7 : 1);
    usleep(300000);
    FILE* f = fopen(P("/data/system/packages.list"), "a");
    fputs("a.new 10777 0 /data/user/0/a.new default:targetSdkVersion=30 none 0 1 1 @null\n", f), fclose(f);
    waitpid(p, &st, 0);
    is("one just installed waits for it", WEXITSTATUS(st) == 7);
  }
  is("another user's", enters(1010128) == 1);
  {
    int st, p = fork();
    if (p == 0) {
      struct stat s;
      if (nbx_enter(99001, R.c_str()) != 1 || nbx_enter(99002, R.c_str()) != 1) _exit(1);
      _exit(get(op("/system/lib/x.so")) == "lib" && op("/sys/fs/selinux/context", O_RDWR) >= 0 && no(op("/data/data/a.one/f"), EACCES) && no(op("/storage/emulated/0/Download/f"), EACCES) && nbx_fstatat64(AT_FDCWD, P("/data/data"), &s, 0) == 0 ? 7 : 2);
    }
    waitpid(p, &st, 0);
    is("a web page's process: the system's files only", WEXITSTATUS(st) == 7);
  }
  {
    // without all of the answers nothing is refused for them
    auto reads = [](uid_t u) { int st, p = fork(); if (p == 0) _exit(nbx_enter(u, R.c_str()) != 1 ? 9 : (get(op("/dev/__properties__/u:object_r:serialno_prop:s0")) == "serialno") + 2 * (get(op("/dev/__properties__/u:object_r:new_prop:s0")) == "new")); waitpid(p, &st, 0); return WEXITSTATUS(st); };
    is("answers cut short aren't used", reads(99001) == 3 && reads(10123) == 3);
    put("/data/misc/nbox/policy", (std::string(rules) + "end\n").c_str());
    is("whole ones are", reads(99001) == 2 && reads(10123) == 0);
  }
  put("/data/misc/nbox/except", "a.out\n(isolated)\n");
  is("web pages' processes as an exception", enters(99001) == 0 && enters(10123) == 1);
  {
    struct sockaddr_un a = {};
    a.sun_family = AF_UNIX;
    strcpy(a.sun_path + 1, "nboxtest.other");
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (bind(s, reinterpret_cast<struct sockaddr*>(&a), 17) || listen(s, 5)) perror("abstract"), exit(2);
  }
  int r = symlink("storage/emulated/0", P("/sdcard")) | symlink("../data", P("/data/user/0")) | symlink("system/etc", P("/etc")) | symlink("f", P("/data/data/a.one/in")) | symlink("../a.two/f", P("/data/data/a.one/out")) | symlink("../a.two", P("/data/data/a.one/outdir")) | symlink(P("/data/data/a.two/f"), P("/data/data/a.one/abs"));
  if (r) perror("symlink");
  int nb = listen_at("/dev/socket/nbinder", SOCK_STREAM), lg = listen_at("/dev/socket/logdw", SOCK_DGRAM);
  listen_at("/dev/socket/zygote", SOCK_STREAM), listen_at("/dev/socket/property_service", SOCK_STREAM), listen_at("/data/data/a.two/sock", SOCK_STREAM);
  pid_t other = fork();
  if (other == 0) { prctl(PR_SET_PDEATHSIG, SIGKILL); for (;;) pause(); }
  pid_t srv = fork();
  if (srv == 0) {
    prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (fork() == 0) { prctl(PR_SET_PDEATHSIG, SIGKILL); char b[100]; ssize_t n = recv(lg, b, 99, 0); b[n > 0 ? n : 0] = 0; int pid = 0; memcpy(&pid, b + 4, 4); put("/data/data/a.one/logseen", (std::string(b, 4) + std::to_string(pid) + (b + 8)).c_str()); _exit(0); }
    int c = accept(nb, nullptr, nullptr);
    struct { nb_hdr h; nb_attest a; } m;
    char b[100] = {}, o[200];
    if (recv(c, &m, sizeof(m), MSG_WAITALL) != sizeof(m) || m.h.type != NB_ATTEST || read(c, b, 99) < 0) _exit(1);
    int n = snprintf(o, sizeof(o), "%d %u %s %s", m.a.pid, m.a.euid, m.a.context, b);
    if (write(c, o, n) < 0) _exit(1);
    for (;;) pause();
  }
  {
    int m = open("/dev/ptmx", O_RDWR | O_NOCTTY), no_lock = 0;
    if (m >= 0 && !ioctl(m, TIOCSPTLCK, &no_lock)) snprintf(g_tty, sizeof(g_tty), "%s", ptsname(m));
  }
  g_mate = fork();
  if (g_mate == 0) { setpgid(0, 0); prctl(PR_SET_PDEATHSIG, SIGKILL); for (;;) pause(); }
  setpgid(other, other);
  fflush(stdout);
  pid_t p = fork();
  if (p == 0) _exit(app(other, g_mate));
  int st;
  waitpid(p, &st, 0);
  if (WIFSIGNALED(st)) printf("ended by %s\n", strsignal(WTERMSIG(st)));
  {
    FILE* f = fopen(P("/data/misc/nbox/refused"), "r");
    char l[600];
    int n = 0, had = 0;
    while (f && fgets(l, sizeof(l), f)) n++, had += strstr(l, "a.one open ") == l && strstr(l, "/data/misc/nbox/refused\n");
    if (had != 1 || n > 200) printf("WRONG: the record of what was refused (%d lines, %d)\n", n, had), st = 1 << 8;
  }
  kill(other, SIGKILL), kill(srv, SIGKILL), kill(g_mate, SIGKILL);
  usleep(200000);
  int left = system("for p in $(pgrep -x nbox); do echo \"a helper is left: $p\"; done");
  (void)left;
  r = system(("rm -rf '" + base + "'").c_str());
  return WIFEXITED(st) ? WEXITSTATUS(st) : 1;
}
