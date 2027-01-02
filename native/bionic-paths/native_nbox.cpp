/* nbox: an app kept apart from the others. See native_nbox.h. */

#if defined(__LP64__)  // (nothing 32-bit runs in native mode: native_root.cpp leaves it out there)
#include "native_nbox.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <sys/xattr.h>
#include <unistd.h>

#include "nbinder_proto.h"

#if defined(__aarch64__)
#define NBOX_ARCH AUDIT_ARCH_AARCH64
#elif defined(__x86_64__)
#define NBOX_ARCH AUDIT_ARCH_X86_64  // (tests only)
#endif

// The kernel's calls, past libc's own versions of them.
#if defined(NBOX_HOST_TEST)
#define RAW(name, ...) ((long)syscall(__NR_##name, ##__VA_ARGS__))
#else
extern "C" long __nrp_syscall(long, ...);
#define RAW(name, ...) __nrp_syscall(__NR_##name, ##__VA_ARGS__)
#endif

namespace {

enum Op : uint32_t {
  OPEN = 1, ACCESS, CHMOD, CHOWN, STAT, LINK, MKDIR, MKNOD, READLINK, RENAME, SYMLINK, UNLINK,
  UTIMENS, TRUNCATE, STATFS, CHDIR, SETXATTR, GETXATTR, LISTXATTR, REMOVEXATTR, STATX, WATCH,
  BIND, CONNECT, KILL,
};

enum : uint32_t { DIR1 = 1, DIR2 = 2, EXTRA = 4 };  // fds that came along, in this order

// A request: this, then path 1, path 2 (each with its NUL) and a value.
struct Ask {
  uint32_t op, fds;
  int32_t tid;
  uint32_t len1, len2, len3;  // len3: the value's size, or room for an answer
  int64_t a[4];
};
struct Answer {
  int64_t ret;
  int32_t err;
  uint32_t len;
};
constexpr size_t kMaxValue = 16384;

// ------------------------------------------------------------------ in the app

// Local tests run under qemu-user, which has no seccomp: with this variable set, and
// only if the kernel can't filter (shut() below), libc itself plays the filter.
bool pretend() {
  static int state;  // 0: not looked, 1: no, 2: yes
  if (state == 0) {
    if (environ == nullptr) return false;
    state = getenv(NBOX_PRETEND_VAR) ? 2 : 1;
  }
  if (state == 1) return false;
  int saved = errno;
  bool in = RAW(fcntl, NBOX_FD, F_GETFD) >= 0;
  errno = saved;
  return in;
}
#define TRY(name, ...) (pretend() ? (errno = NBOX_REFUSED, -1L) : RAW(name, ##__VA_ARGS__))

bool g_boxed;  // once in a box, always
bool refused(long r) {
  if (r != -1 || errno != NBOX_REFUSED) return false;
  __atomic_store_n(&g_boxed, true, __ATOMIC_RELAXED);
  return true;
}

// An app in a box can't look at its own fd table by path cheaply; this asks the filter.
bool boxed() {
  int saved = errno;
  // (with a filter of the app's own on top, as Chromium's, its answer is what shows for
  // the calls that both refuse; openat() is none of those, see syscall() in native_root.cpp)
  bool b = __atomic_load_n(&g_boxed, __ATOMIC_RELAXED) || refused(TRY(openat, -1, "", 0, 0));
  errno = saved;
  return b;
}

struct Call {
  Ask q = {};
  const char *p1 = nullptr, *p2 = nullptr;
  const void* value = nullptr;
  int dir1 = -1, dir2 = -1, extra = -1;
  void* out = nullptr;
  size_t room = 0;
  int* fd = nullptr;  // where a new fd goes
};

long ask(Call& c) {
  int pair[2];
  if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) != 0) return -1;
  c.q.tid = static_cast<int32_t>(RAW(gettid));
  c.q.len1 = c.p1 ? strlen(c.p1) + 1 : 0;
  c.q.len2 = c.p2 ? strlen(c.p2) + 1 : 0;
  int send[4] = {pair[1]};
  int n = 1;
  // (a dir fd matters only to a relative path, or to none)
  if (c.dir1 >= 0 && !(c.p1 && c.p1[0] == '/')) c.q.fds |= DIR1, send[n++] = c.dir1;
  if (c.dir2 >= 0 && !(c.p2 && c.p2[0] == '/')) c.q.fds |= DIR2, send[n++] = c.dir2;
  if (c.extra >= 0) c.q.fds |= EXTRA, send[n++] = c.extra;
  struct iovec v[4] = {{&c.q, sizeof(c.q)}, {const_cast<char*>(c.p1), c.q.len1},
                       {const_cast<char*>(c.p2), c.q.len2},
                       {const_cast<void*>(c.value), c.value ? c.q.len3 : 0}};
  alignas(struct cmsghdr) char ctl[CMSG_SPACE(sizeof(send))] = {};
  struct msghdr m = {};
  m.msg_iov = v, m.msg_iovlen = 4;
  m.msg_control = ctl, m.msg_controllen = CMSG_SPACE(n * sizeof(int));
  struct cmsghdr* h = CMSG_FIRSTHDR(&m);
  h->cmsg_level = SOL_SOCKET, h->cmsg_type = SCM_RIGHTS, h->cmsg_len = CMSG_LEN(n * sizeof(int));
  memcpy(CMSG_DATA(h), send, n * sizeof(int));
  ssize_t r;
  do r = sendmsg(NBOX_FD, &m, MSG_NOSIGNAL); while (r < 0 && errno == EINTR);
  int e = errno;
  RAW(close, pair[1]);
  if (r < 0) {  // no helper: nothing opens
    RAW(close, pair[0]);
    errno = e == EBADF || e == EPIPE || e == ECONNRESET ? EACCES : e;
    return -1;
  }
  Answer a = {};
  int got = -1;
  struct iovec w[2] = {{&a, sizeof(a)}, {c.out, c.room}};
  struct msghdr g = {};
  alignas(struct cmsghdr) char gctl[CMSG_SPACE(sizeof(int))];
  g.msg_iov = w, g.msg_iovlen = 2;
  g.msg_control = gctl, g.msg_controllen = sizeof(gctl);
  do r = recvmsg(pair[0], &g, MSG_CMSG_CLOEXEC); while (r < 0 && errno == EINTR);
  RAW(close, pair[0]);
  if (r < static_cast<ssize_t>(sizeof(a))) {
    errno = EACCES;
    return -1;
  }
  h = CMSG_FIRSTHDR(&g);
  if (h && h->cmsg_level == SOL_SOCKET && h->cmsg_type == SCM_RIGHTS) memcpy(&got, CMSG_DATA(h), sizeof(int));
  if (got >= 0) {
    if (c.fd) *c.fd = got; else RAW(close, got);
  }
  if (a.ret == -1) errno = a.err;
  return a.ret;
}

long simple(Op op, int dir, const char* path, int64_t x = 0, int64_t y = 0, int64_t z = 0) {
  Call c;
  c.q.op = op, c.p1 = path, c.dir1 = dir;
  c.q.a[0] = x, c.q.a[1] = y, c.q.a[2] = z;
  return ask(c);
}
long filling(Op op, int dir, const char* path, void* out, size_t room, int64_t x = 0, int64_t y = 0,
             const char* name = nullptr) {
  Call c;
  c.q.op = op, c.p1 = path, c.p2 = name, c.dir1 = dir, c.out = out, c.room = room;
  c.q.len3 = static_cast<uint32_t>(room > kMaxValue ? kMaxValue : room);
  c.q.a[0] = x, c.q.a[1] = y;
  return ask(c);
}

long set_xattr(int fd, const char* path, const char* name, const void* value, size_t size, int flags,
               bool follow) {
  if (size > kMaxValue) {
    errno = E2BIG;
    return -1;
  }
  Call c;
  c.q.op = SETXATTR, c.p1 = path, c.p2 = name, c.dir1 = fd;
  c.value = size ? value : nullptr, c.q.len3 = static_cast<uint32_t>(size);
  c.q.a[0] = flags, c.q.a[1] = follow;
  return ask(c);
}

// The helper's socket takes fd's place, with its flags.
int take_place(int fd, int got) {
  int fl = fcntl(fd, F_GETFL), fdfl = fcntl(fd, F_GETFD);
  if (fl >= 0 && (fl & O_NONBLOCK)) fcntl(got, F_SETFL, fcntl(got, F_GETFL) | O_NONBLOCK);
  int r = dup3(got, fd, (fdfl & FD_CLOEXEC) ? O_CLOEXEC : 0);
  RAW(close, got);
  return r == fd ? 0 : -1;
}

int named_socket(Op op, int fd, const struct sockaddr* addr, socklen_t len) {
  const auto* un = reinterpret_cast<const struct sockaddr_un*>(addr);
  constexpr size_t kOff = offsetof(struct sockaddr_un, sun_path);
  char path[sizeof(un->sun_path) + 1] = {};
  // (a name that is no path is everyone's: "abstract", and only between an app's own)
  bool abstract = len > kOff + 1 && len <= sizeof(*un) && un->sun_path[0] == '\0';
  if (!abstract && (len <= kOff || len > sizeof(*un) || un->sun_path[0] != '/')) {
    errno = op == BIND ? EACCES : ECONNREFUSED;
    return -1;
  }
  if (!abstract) memcpy(path, un->sun_path, len - kOff);
  int type = SOCK_STREAM, got = -1;
  socklen_t tl = sizeof(type);
  getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &tl);
  Call c;
  c.q.op = op, c.q.a[0] = type, c.fd = &got;
  if (abstract) c.value = un->sun_path + 1, c.q.len3 = static_cast<uint32_t>(len - kOff - 1);
  else c.p1 = path;
  if (ask(c) != 0) return -1;
  return take_place(fd, got);
}

}  // namespace

int nbx_openat(int dir, const char* path, int flags, int mode) {
  long r = TRY(openat, dir, path, flags, mode);
  if (!refused(r)) return static_cast<int>(r);
  int fd = -1;
  Call c;
  c.q.op = OPEN, c.p1 = path, c.dir1 = dir, c.fd = &fd, c.q.a[0] = flags, c.q.a[1] = mode;
  if (ask(c) == -1) return -1;
  if (!(flags & O_CLOEXEC)) fcntl(fd, F_SETFD, 0);
  // the first terminal a session's leader opens is the session's (the helper did the open)
  if (!(flags & (O_NOCTTY | O_PATH)) && path && strncmp(path, "/dev/pts/", 9) == 0 && RAW(getsid, 0) == RAW(getpid)) {
    int e = errno;
    RAW(ioctl, fd, TIOCSCTTY, 0);
    errno = e;
  }
  return fd;
}
int nbx_faccessat(int dir, const char* path, int mode) {
  long r = TRY(faccessat, dir, path, mode);
  return static_cast<int>(refused(r) ? simple(ACCESS, dir, path, mode) : r);
}
int nbx_fchmodat(int dir, const char* path, mode_t mode) {
  long r = TRY(fchmodat, dir, path, mode);
  return static_cast<int>(refused(r) ? simple(CHMOD, dir, path, mode) : r);
}
int nbx_fchmod(int fd, mode_t mode) {
  long r = TRY(fchmod, fd, mode);
  return static_cast<int>(refused(r) ? simple(CHMOD, fd, nullptr, mode) : r);
}
int nbx_fchownat(int dir, const char* path, uid_t u, gid_t g, int flags) {
  long r = TRY(fchownat, dir, path, u, g, flags);
  return static_cast<int>(refused(r) ? simple(CHOWN, dir, path, u, g, flags) : r);
}
int nbx_fstatat64(int dir, const char* path, struct stat* st, int flags) {
  long r = TRY(newfstatat, dir, path, st, flags);
  if (!refused(r)) return static_cast<int>(r);
  if (path && !*path && (flags & AT_EMPTY_PATH) && dir >= 0) return static_cast<int>(RAW(fstat, dir, st));
  return static_cast<int>(filling(STAT, dir, path, st, sizeof(*st), flags));
}
int nbx_linkat(int d1, const char* p1, int d2, const char* p2, int flags) {
  long r = TRY(linkat, d1, p1, d2, p2, flags);
  if (!refused(r)) return static_cast<int>(r);
  Call c;
  c.q.op = LINK, c.p1 = p1, c.p2 = p2, c.dir1 = d1, c.dir2 = d2, c.q.a[0] = flags;
  return static_cast<int>(ask(c));
}
int nbx_mkdirat(int dir, const char* path, mode_t mode) {
  long r = TRY(mkdirat, dir, path, mode);
  return static_cast<int>(refused(r) ? simple(MKDIR, dir, path, mode) : r);
}
int nbx_mknodat(int dir, const char* path, mode_t mode, dev_t dev) {
  long r = TRY(mknodat, dir, path, mode, dev);
  return static_cast<int>(refused(r) ? simple(MKNOD, dir, path, mode) : r);
}
ssize_t nbx_readlinkat(int dir, const char* path, char* buf, size_t size) {
  long r = TRY(readlinkat, dir, path, buf, size);
  return refused(r) ? filling(READLINK, dir, path, buf, size) : r;
}
int nbx_renameat2(int d1, const char* p1, int d2, const char* p2, unsigned flags) {
  long r = TRY(renameat2, d1, p1, d2, p2, flags);
  if (!refused(r)) return static_cast<int>(r);
  Call c;
  c.q.op = RENAME, c.p1 = p1, c.p2 = p2, c.dir1 = d1, c.dir2 = d2, c.q.a[0] = flags;
  return static_cast<int>(ask(c));
}
int nbx_symlinkat(const char* target, int dir, const char* path) {
  long r = TRY(symlinkat, target, dir, path);
  if (!refused(r)) return static_cast<int>(r);
  Call c;
  c.q.op = SYMLINK, c.p1 = path, c.p2 = target, c.dir1 = dir;
  return static_cast<int>(ask(c));
}
int nbx_unlinkat(int dir, const char* path, int flags) {
  long r = TRY(unlinkat, dir, path, flags);
  return static_cast<int>(refused(r) ? simple(UNLINK, dir, path, flags) : r);
}
int nbx_utimensat(int dir, const char* path, const struct timespec* times, int flags) {
  long r = TRY(utimensat, dir, path, times, flags);
  if (!refused(r)) return static_cast<int>(r);
  Call c;
  c.q.op = UTIMENS, c.p1 = path, c.dir1 = dir, c.q.a[0] = flags;
  c.value = times, c.q.len3 = times ? 2 * sizeof(*times) : 0;
  return static_cast<int>(ask(c));
}
int nbx_truncate(const char* path, off_t length) {
  long r = TRY(truncate, path, length);
  return static_cast<int>(refused(r) ? simple(TRUNCATE, -1, path, length) : r);
}
int nbx_statfs(const char* path, struct statfs* buf) {
  long r = TRY(statfs, path, buf);
  return static_cast<int>(refused(r) ? filling(STATFS, -1, path, buf, sizeof(*buf)) : r);
}
int nbx_chdir(const char* path) {
  long r = TRY(chdir, path);
  if (!refused(r)) return static_cast<int>(r);
  int fd = -1;
  Call c;
  c.q.op = CHDIR, c.p1 = path, c.fd = &fd;
  if (ask(c) != 0) return -1;
  r = RAW(fchdir, fd);
  int e = errno;
  RAW(close, fd);
  errno = e;
  return static_cast<int>(r);
}
int nbx_setxattr(const char* path, const char* name, const void* v, size_t n, int flags) {
  long r = TRY(setxattr, path, name, v, n, flags);
  return static_cast<int>(refused(r) ? set_xattr(-1, path, name, v, n, flags, true) : r);
}
int nbx_lsetxattr(const char* path, const char* name, const void* v, size_t n, int flags) {
  long r = TRY(lsetxattr, path, name, v, n, flags);
  return static_cast<int>(refused(r) ? set_xattr(-1, path, name, v, n, flags, false) : r);
}
int nbx_fsetxattr(int fd, const char* name, const void* v, size_t n, int flags) {
  long r = TRY(fsetxattr, fd, name, v, n, flags);
  return static_cast<int>(refused(r) ? set_xattr(fd, nullptr, name, v, n, flags, true) : r);
}
ssize_t nbx_getxattr(const char* path, const char* name, void* v, size_t n) {
  long r = TRY(getxattr, path, name, v, n);
  return refused(r) ? filling(GETXATTR, -1, path, v, n, 1, 0, name) : r;
}
ssize_t nbx_lgetxattr(const char* path, const char* name, void* v, size_t n) {
  long r = TRY(lgetxattr, path, name, v, n);
  return refused(r) ? filling(GETXATTR, -1, path, v, n, 0, 0, name) : r;
}
ssize_t nbx_listxattr(const char* path, char* v, size_t n) {
  long r = TRY(listxattr, path, v, n);
  return refused(r) ? filling(LISTXATTR, -1, path, v, n, 1) : r;
}
ssize_t nbx_llistxattr(const char* path, char* v, size_t n) {
  long r = TRY(llistxattr, path, v, n);
  return refused(r) ? filling(LISTXATTR, -1, path, v, n, 0) : r;
}
int nbx_removexattr(const char* path, const char* name) {
  long r = TRY(removexattr, path, name);
  return static_cast<int>(refused(r) ? filling(REMOVEXATTR, -1, path, nullptr, 0, 1, 0, name) : r);
}
int nbx_lremovexattr(const char* path, const char* name) {
  long r = TRY(lremovexattr, path, name);
  return static_cast<int>(refused(r) ? filling(REMOVEXATTR, -1, path, nullptr, 0, 0, 0, name) : r);
}
int nbx_fremovexattr(int fd, const char* name) {
  long r = TRY(fremovexattr, fd, name);
  return static_cast<int>(refused(r) ? filling(REMOVEXATTR, fd, nullptr, nullptr, 0, 1, 0, name) : r);
}
int nbx_statx(int dir, const char* path, int flags, unsigned mask, struct statx* buf) {
  long r = TRY(statx, dir, path, flags, mask, buf);
  return static_cast<int>(refused(r) ? filling(STATX, dir, path, buf, sizeof(*buf), flags, mask) : r);
}
int nbx_inotify_add_watch(int fd, const char* path, uint32_t mask) {
  long r = TRY(inotify_add_watch, fd, path, mask);
  if (!refused(r)) return static_cast<int>(r);
  Call c;
  c.q.op = WATCH, c.p1 = path, c.extra = fd, c.q.a[0] = mask;
  return static_cast<int>(ask(c));
}
// A local socket can't be made in a box (it could name anyone's). One end of a
// pair stands for it, until the helper's takes its place in bind() or connect().
int nbx_socket(int domain, int type, int protocol) {
  long r = domain == AF_UNIX ? TRY(socket, domain, type, protocol) : RAW(socket, domain, type, protocol);
  if (!refused(r)) return static_cast<int>(r);
  int kind = type & ~(SOCK_CLOEXEC | SOCK_NONBLOCK), pair[2];
  // (a datagram socket could still send to any name; whole packets go this way too)
  if (kind == SOCK_DGRAM) kind = SOCK_SEQPACKET;
  if (socketpair(AF_UNIX, kind | (type & (SOCK_CLOEXEC | SOCK_NONBLOCK)), 0, pair) != 0) return -1;
  RAW(close, pair[1]);
  return pair[0];
}
int nbx_bind(int fd, const struct sockaddr* addr, socklen_t len) {
  if (addr && len >= sizeof(sa_family_t) && addr->sa_family == AF_UNIX && boxed())
    return named_socket(BIND, fd, addr, len);
  return static_cast<int>(RAW(bind, fd, addr, len));
}
int nbx_connect(int fd, const struct sockaddr* addr, socklen_t len) {
  if (addr && len >= sizeof(sa_family_t) && addr->sa_family == AF_UNIX && boxed())
    return named_socket(CONNECT, fd, addr, len);
  return static_cast<int>(RAW(connect, fd, addr, len));
}
int nbx_close(int fd) {
  if (fd == NBOX_FD && boxed()) {  // some programs close whatever they find
    errno = EBADF;
    return -1;
  }
  return static_cast<int>(RAW(close, fd));
}

// (the filter lets a process signal itself only, and not one it started)
int nbx_kill(pid_t pid, int sig) {
  long r = TRY(kill, pid, sig);
  return static_cast<int>(refused(r) ? simple(KILL, -1, nullptr, pid, sig) : r);
}
int nbx_tgkill(pid_t pid, pid_t tid, int sig) {
  long r = TRY(tgkill, pid, tid, sig);
  return static_cast<int>(refused(r) ? simple(KILL, -1, nullptr, pid, sig, tid) : r);
}
long nbx_syscall(long number, const long* a) {
  auto s = [&](int i) { return reinterpret_cast<const char*>(a[i]); };
  auto out = [&](int i) { return reinterpret_cast<void*>(a[i]); };
  auto i = [&](int k) { return static_cast<int>(a[k]); };
  switch (number) {
    case __NR_openat: return nbx_openat(i(0), s(1), i(2), i(3));
    case __NR_faccessat: return nbx_faccessat(i(0), s(1), i(2));
    case __NR_fchmodat: return nbx_fchmodat(i(0), s(1), static_cast<mode_t>(a[2]));
    case __NR_fchmod: return nbx_fchmod(i(0), static_cast<mode_t>(a[1]));
    case __NR_newfstatat: return nbx_fstatat64(i(0), s(1), static_cast<struct stat*>(out(2)), i(3));
    case __NR_statx: return nbx_statx(i(0), s(1), i(2), static_cast<unsigned>(a[3]), static_cast<struct statx*>(out(4)));
    case __NR_readlinkat: return nbx_readlinkat(i(0), s(1), static_cast<char*>(out(2)), static_cast<size_t>(a[3]));
    case __NR_mkdirat: return nbx_mkdirat(i(0), s(1), static_cast<mode_t>(a[2]));
    case __NR_unlinkat: return nbx_unlinkat(i(0), s(1), i(2));
    case __NR_linkat: return nbx_linkat(i(0), s(1), i(2), s(3), i(4));
    case __NR_symlinkat: return nbx_symlinkat(s(0), i(1), s(2));
    case __NR_renameat: return nbx_renameat2(i(0), s(1), i(2), s(3), 0);
    case __NR_renameat2: return nbx_renameat2(i(0), s(1), i(2), s(3), static_cast<unsigned>(a[4]));
    case __NR_utimensat: return nbx_utimensat(i(0), s(1), static_cast<struct timespec*>(out(2)), i(3));
    case __NR_inotify_add_watch: return nbx_inotify_add_watch(i(0), s(1), static_cast<uint32_t>(a[2]));
    case __NR_socket: return nbx_socket(i(0), i(1), i(2));
    case __NR_kill: return nbx_kill(i(0), i(1));
    case __NR_tgkill:
    case __NR_rt_tgsigqueueinfo: return nbx_tgkill(i(0), i(1), i(2));
    default: errno = ENOSYS; return -1;  // (newer calls: programs then use the older)
  }
}

// ------------------------------------------------------------------ the helper
#if defined(NBOX_ARCH)
namespace {

// One thread, its own process: fixed buffers (bionic allows small frames only).
// One thread also means that between the check of a name and its use here nothing
// in the app's folders changes: the app can change them only through this helper.
constexpr int kMaxPackages = 8;
struct Helper {
  char root[PATH_MAX];  // as the kernel names it
  size_t root_len;
  char package[kMaxPackages][256];  // more than one: they share the uid
  int packages;                     // 0: a process without an app's rights
  char context[96];                 // its SELinux context by Android's policy, "": no answers from it
  char props[16384];                // "\nLABEL\nLABEL...\n": the properties that policy lets it read
  uid_t uid;
  ino_t box;    // the app's end of our socket: what all in the box have at NBOX_FD
  pid_t from;  // who asks: the kernel says so
  int tid;
  char canon[2][PATH_MAX + 256];
  char link[PATH_MAX];
  char walk[PATH_MAX + 32];
  char proc[PATH_MAX + 64];
  char in[sizeof(Ask) + 2 * PATH_MAX + kMaxValue];
  char out[kMaxValue];
};
Helper* H;

enum Right { NONE, LOOK, READ, WRITE };  // LOOK: may be passed through and seen, not listed

bool under(const char* p, const char* dir) {
  size_t n = strlen(dir);
  return strncmp(p, dir, n) == 0 && (p[n] == '\0' || p[n] == '/');
}
// "DIR/NUMBER/PACKAGE" and below, or "DIR/PACKAGE" without the number
bool own(const char* p, const char* dir, bool user) {
  size_t n = strlen(dir);
  if (strncmp(p, dir, n) != 0 || p[n] != '/') return false;
  p += n + 1;
  if (user) {
    char* end;
    unsigned long u = strtoul(p, &end, 10);
    if (end == p || *end != '/' || u != H->uid / 100000) return false;
    p = end + 1;
  }
  for (int i = 0; i < H->packages; i++) if (under(p, H->package[i])) return true;
  return false;
}
// The files all apps share (Download, DCIM...): Android's permissions for them aren't
// checked here. What apps have to themselves in there stays theirs.
Right shared_right(const char* p) {
  static const char* const kShared[] = {"/storage/emulated", "/data/media"};
  static const char* const kOwn[] = {"/Android/data", "/Android/media", "/Android/obb"};
  for (const char* dir : kShared) {
    size_t n = strlen(dir);
    if (strncmp(p, dir, n) != 0 || p[n] != '/') continue;
    char* end;
    unsigned long u = strtoul(p + n + 1, &end, 10);
    if (end == p + n + 1 || (*end && *end != '/') || u != H->uid / 100000 || !H->packages) return NONE;
    if (*end == '\0') return READ;  // (the folder itself stays)
    if (!under(end, "/Android")) return WRITE;
    if (strcmp(end, "/Android") == 0) return READ;
    for (const char* d : kOwn) {
      if (strcmp(end, d) == 0) return LOOK;
      if (under(end, d)) return own(end, d, false) ? WRITE : NONE;
    }
    return WRITE;
  }
  return NONE;
}
// Code that Play services has for the apps using it ("dynamite modules")
Right module_right(const char* p) {
  static const char kUserDe[] = "/data/user_de/", kGms[] = "/com.google.android.gms";
  if (strncmp(p, kUserDe, sizeof(kUserDe) - 1) != 0) return NONE;
  char* end;
  unsigned long u = strtoul(p + sizeof(kUserDe) - 1, &end, 10);
  if (u != H->uid / 100000 || !under(end, kGms)) return NONE;
  end += sizeof(kGms) - 1;
  return *end == '\0' ? LOOK : under(end, "/app_chimera") ? READ : NONE;
}
// p is a folder on the way to one of the app's
bool on_the_way(const char* p) {
  static const char* const kWay[] = {
      "/", "/data", "/data/data", "/data/user", "/data/user/0", "/data/user_de", "/data/user_de/0",
      "/data/app", "/data/misc", "/data/misc/profiles", "/data/misc/profiles/cur",
      "/data/misc/profiles/cur/0", "/data/media", "/storage", "/storage/self", "/storage/self/primary",
      "/storage/emulated", "/mnt", "/mnt/user", "/mnt/user/0", "/mnt/expand", "/sdcard", "/dev", "/dev/socket", "/data/local", "/data/local/tmp", "/data/cache"};
  for (const char* k : kWay) if (strcmp(p, k) == 0) return true;
  return false;
}

// The only sockets an app needs by name.
bool known_socket(const char* p) {
  static const char* const kSockets[] = {NB_SOCKET, "/dev/socket/logdw", "/dev/socket/dnsproxyd",
                                         "/dev/socket/fwmarkd", "/dev/socket/naudio",
                                         "/dev/socket/tombstoned_java_trace", "/dev/socket/tombstoned_crash"};
  for (const char* k : kSockets) if (strcmp(p, k) == 0) return true;
  return false;
}

// May it read the properties in `name`, a file of /dev/__properties__ ("u:object_r:LABEL:s0")?
bool property(const char* name) {
  if (!H->context[0] || strncmp(name, "u:object_r:", 11) != 0) return true;
  char want[128];
  int n = snprintf(want, sizeof(want), "\n%s", name + 11);
  char* end = n < static_cast<int>(sizeof(want)) - 1 ? strchr(want, ':') : nullptr;
  if (!end) return false;
  strcpy(end, "\n");
  return strstr(H->props, want) != nullptr;
}

Right image_right(const char* p) {
  static const char* const kRead[] = {
      "/system", "/system_ext", "/product", "/vendor", "/odm", "/apex", "/linkerconfig",
      "/dev/__properties__", "/data/app", "/data/dalvik-cache", "/data/resource-cache", "/data/fonts",
      "/data/misc/shared_relro", "/data/misc/apexdata", "/data/misc/user/0/cacerts-added", "/data/misc/keychain",
      "/data/misc/textclassifier", "/data/misc/zoneinfo", "/data/misc/fontconfig", "/dev/socket/.nids",
      "/sys/fs/selinux", "/proc", "/etc", "/bin", "/init", "/cache", "/d", "/adb_keys"};
  if (own(p, "/data/data", false) || own(p, "/data/user", true) || own(p, "/data/user_de", true) ||
      own(p, "/data/misc/profiles/cur", true))
    return WRITE;
  if (Right r = shared_right(p)) return r;
  if (Right r = module_right(p)) return r;
  if (strncmp(p, "/dev/__properties__/", 20) == 0 && !property(p + 20)) return NONE;
  for (const char* k : kRead) if (under(p, k)) return READ;
  return on_the_way(p) || known_socket(p) ? LOOK : NONE;  // (access() on /dev/binder asks for nbinder's)
}

Right host_right(const char* p) {
  if (under(p, "/proc")) {
    if (p[5] == '\0') return READ;  // (who is there, not what they do: programs want it open to look at themselves)
    char* end;
    unsigned long pid = strtoul(p + 6, &end, 10);
    if (end != p + 6) return pid == static_cast<unsigned long>(H->from) ? WRITE : NONE;
    return READ;  // (the phone's rules for apps decide the rest)
  }
  if (under(p, "/sys")) return READ;
  if (under(p, "/dev")) {
    static const char* const kDev[] = {"/dev/null", "/dev/zero", "/dev/full", "/dev/random", "/dev/urandom",
                                       "/dev/mali0", "/dev/ion", "/dev/dma_heap", "/dev/ptmx", "/dev/pts",
                                       "/dev/tty"};
    for (const char* k : kDev) if (under(p, k)) return WRITE;
    if (strncmp(p, "/dev/ashmem", 11) == 0) return WRITE;
    return p[4] == '\0' ? LOOK : NONE;
  }
  return NONE;
}

Right right_of(const char* canon) {
  if (strncmp(canon, H->root, H->root_len) == 0 && (canon[H->root_len] == '/' || canon[H->root_len] == '\0')) {
    const char* p = canon + H->root_len;
    return image_right(*p ? p : "/");
  }
  return host_right(canon);
}

// What a path came to: `name` in the open folder `parent` ("": the thing open
// there itself), and how the kernel names it. Links were followed here, each
// checked, so the kernel has none left to follow, but /proc's own.
struct Place {
  int parent = -1;
  char name[NAME_MAX + 1] = {};
  const char* canon = nullptr;
  bool magic = false;  // /proc/PID/fd/N and such: an open thing, not a path
  bool nothing = false;  // the thing open has no path (a pipe, memory)
  ~Place() { if (parent >= 0) RAW(close, parent); }
};

int fd_name(int fd, char* buf, size_t size) {
  char p[40];
  snprintf(p, sizeof(p), "/proc/self/fd/%d", fd);
  long n = RAW(readlinkat, AT_FDCWD, p, buf, size - 1);
  if (n < 0) return -1;
  buf[n] = '\0';
  return 0;
}

int find(Place* at, int slot, int dir, const char* path, bool follow) {
  char* canon = H->canon[slot];
  constexpr size_t kCanon = sizeof(H->canon[0]);
  at->canon = canon;
  if (path == nullptr || *path == '\0') {
    if (dir < 0) return ENOENT;
    at->parent = static_cast<int>(RAW(fcntl, dir, F_DUPFD_CLOEXEC, 3));
    if (at->parent < 0 || fd_name(at->parent, canon, kCanon) != 0) return EBADF;
    at->nothing = canon[0] != '/' || strncmp(canon, "/memfd:", 7) == 0;
    return 0;
  }
  if (strlen(path) >= PATH_MAX) return ENAMETOOLONG;
  char* p = H->walk;
  strcpy(p, path);
  int base = dir, held = -1;  // held: a folder of ours that base is
  int err = 0;
  for (int links = 0;; links++) {
    if (links > 40) { err = ELOOP; break; }
    // the asker's own /proc, not ours
    // ("self/fd" in an open /proc as well: so Chromium looks at its own)
    if ((under(p, "self") || under(p, "thread-self")) && base >= 0 && fd_name(base, H->proc, sizeof(H->proc)) == 0 &&
        strcmp(H->proc, "/proc") == 0) {
      size_t pn = strlen(p);
      if (pn + 7 > sizeof(H->walk)) { err = ENAMETOOLONG; break; }
      memmove(H->walk + 6, p, pn + 1);
      memcpy(H->walk, "/proc/", 6);
      p = H->walk;
    }
    size_t skip = under(p, "/proc/self") ? 10 : under(p, "/proc/thread-self") ? 17 : 0;
    if (skip) {
      if (skip == 10) snprintf(H->proc, sizeof(H->proc), "/proc/%d%s", H->from, p + skip);
      else snprintf(H->proc, sizeof(H->proc), "/proc/%d/task/%d%s", H->from, H->tid, p + skip);
      if (strlen(H->proc) >= sizeof(H->walk)) { err = ENAMETOOLONG; break; }
      strcpy(p, H->proc);
    }
    size_t n = strlen(p);
    bool folder = false;
    while (n > 1 && p[n - 1] == '/') p[--n] = '\0', folder = true;
    char* slash = strrchr(p, '/');
    char* last = slash ? slash + 1 : p;
    if (strlen(last) > NAME_MAX) { err = ENAMETOOLONG; break; }
    bool whole = *last == '\0' || strcmp(last, ".") == 0 || strcmp(last, "..") == 0;
    if (at->parent >= 0) RAW(close, at->parent), at->parent = -1;
    if (whole) {
      at->name[0] = '\0';
      at->parent = static_cast<int>(RAW(openat, base, p, O_PATH | O_DIRECTORY | O_CLOEXEC, 0));
    } else {
      strcpy(at->name, last);
      if (slash == p) p = const_cast<char*>("/"); else if (slash) *slash = '\0'; else p = const_cast<char*>(".");
      at->parent = static_cast<int>(RAW(openat, base, p, O_PATH | O_DIRECTORY | O_CLOEXEC, 0));
      p = H->walk;
    }
    if (at->parent < 0) { err = errno; break; }
    if (fd_name(at->parent, canon, kCanon) != 0) { err = errno; break; }
    // no telling what's there from an error, if the folder isn't to be seen
    if (right_of(canon) == NONE && !(canon[1] == '\0' && strcmp(at->name, "proc") == 0)) { err = EACCES; break; }
    if (whole) break;
    size_t cl = strlen(canon);
    snprintf(canon + cl, kCanon - cl, "%s%s", cl == 1 ? "" : "/", at->name);
    if (!follow && !folder) break;
    long k = RAW(readlinkat, at->parent, at->name, H->link, sizeof(H->link) - 1);
    if (k < 0) break;  // not a link, or nothing there
    H->link[k] = '\0';
    if (strncmp(canon, "/proc/", 6) == 0) {
      const char* c = strchr(canon + 6, '/');  // "/proc/PID" + c
      if (c && strncmp(canon, "/proc/self", 10) != 0) {
        // an open thing of the asker's: what it is decides
        if (right_of(canon) == NONE) { err = EACCES; break; }
        at->magic = true;
        at->nothing = H->link[0] != '/' || strncmp(H->link, "/memfd:", 7) == 0;
        if (!at->nothing) {
          // (the kernel marks a removed file's name; it has no other)
          size_t ln = strlen(H->link);
          if (ln > 10 && strcmp(H->link + ln - 10, " (deleted)") == 0) H->link[ln - 10] = '\0';
          snprintf(canon, kCanon, "%s", H->link);
        }
        break;
      }
    }
    if (H->link[0] != '/') {  // from the folder the link is in
      if (held >= 0) RAW(close, held);
      held = at->parent, at->parent = -1;
      base = held;
    }
    strcpy(p, H->link);
  }
  if (held >= 0) RAW(close, held);
  return err;
}

int allow(const Place& at, Right want) {
  if (at.nothing) return 0;
  Right r = right_of(at.canon);
  return r >= want ? 0 : EACCES;
}

// The same thing by a path that has no links left in it, for calls without an *at.
const char* by_path(const Place& at) {
  if (at.name[0]) snprintf(H->proc, sizeof(H->proc), "/proc/self/fd/%d/%s", at.parent, at.name);
  else snprintf(H->proc, sizeof(H->proc), "/proc/self/fd/%d", at.parent);
  return H->proc;
}

int write_all(int fd, const void* p, size_t n) { return send(fd, p, n, MSG_NOSIGNAL) == static_cast<ssize_t>(n) ? 0 : -1; }

int make_socket(Op op, const Place& at, int type, int* fd) {
  const char* c = at.canon;
  const char* p = strncmp(c, H->root, H->root_len) == 0 ? c + H->root_len : "";
  bool mine = allow(at, WRITE) == 0;
  bool binder = strcmp(p, NB_SOCKET) == 0, log = strcmp(p, "/dev/socket/logdw") == 0;
  if (!mine && (op == BIND || !known_socket(p)))
    return EACCES;
  struct sockaddr_un a = {};
  a.sun_family = AF_UNIX;
  snprintf(a.sun_path, sizeof(a.sun_path), "/proc/self/fd/%d/%.80s", at.parent, at.name);
  if (strlen(at.name) > 80) return ENAMETOOLONG;
  int s = static_cast<int>(RAW(socket, AF_UNIX, (log ? SOCK_DGRAM : type) | SOCK_CLOEXEC, 0));
  if (s < 0) return errno;
  if ((op == BIND ? RAW(bind, s, &a, sizeof(a)) : RAW(connect, s, &a, sizeof(a))) != 0) {
    int e = errno;
    RAW(close, s);
    return e;
  }
  if (binder) {
    // who this connection is for: not for the app to say
    nb_hdr h = {NB_ATTEST, sizeof(nb_attest)};
    nb_attest who = {H->from, H->uid, {}};
    strcpy(who.context, H->context);
    char b[sizeof(h) + sizeof(who)];
    memcpy(b, &h, sizeof(h)), memcpy(b + sizeof(h), &who, sizeof(who));
    if (write_all(s, b, sizeof(b)) != 0) { RAW(close, s); return EACCES; }
  }
  *fd = s;
  return 0;
}

// Is `pid` the app's too: in this box, or the app's in a box of its own?
bool ours(pid_t pid) {
  if (pid <= 1 || pid == RAW(getpid)) return false;
  if (pid == H->from) return true;
  char p[48], l[64], want[64];
  snprintf(p, sizeof(p), "/proc/%d/fd/%d", pid, NBOX_FD);
  snprintf(want, sizeof(want), "socket:[%lu]", static_cast<unsigned long>(H->box));
  long n = RAW(readlinkat, AT_FDCWD, p, l, sizeof(l) - 1);
  if (n > 0 && (l[n] = '\0', strcmp(l, want) == 0)) return true;
  uid_t u;
  return H->packages && nr_recorded_uid(pid, &u) && u == H->uid;
}

// kill(), and tgkill() if tid isn't 0, on the app's own processes
long signal_ours(pid_t pid, int sig, pid_t tid) {
  if (tid) {
    if (!ours(pid)) return errno = EPERM, -1;
    return RAW(tgkill, pid, tid, sig);
  }
  if (pid > 0) {
    if (ours(pid)) return RAW(kill, pid, sig);
    return errno = RAW(kill, pid, 0) == -1 && errno == ESRCH ? ESRCH : EPERM, -1;
  }
  if (pid == -1) return errno = EPERM, -1;
  long group = pid ? -pid : RAW(getpgid, H->from), sent = 0;
  int dir = static_cast<int>(RAW(openat, AT_FDCWD, "/proc", O_RDONLY | O_DIRECTORY | O_CLOEXEC, 0));
  long n;
  while (group > 1 && (n = RAW(getdents64, dir, H->out, sizeof(H->out))) > 0) {
    for (long at = 0; at < n;) {
      // struct linux_dirent64: ino (8), off (8), length (2), type (1), name
      unsigned short len;
      memcpy(&len, H->out + at + 16, sizeof(len));
      char* end;
      const char* name = H->out + at + 19;
      long p = strtol(name, &end, 10);
      if (end != name && *end == '\0' && RAW(getpgid, p) == group && ours(static_cast<pid_t>(p)) &&
          RAW(kill, p, sig) == 0)
        sent++;
      at += len;
    }
  }
  RAW(close, dir);
  return sent ? 0 : (errno = ESRCH, -1);
}

// The terminals made in this box, each held by name only: once it's gone it has no links,
// and another app's may have its number.
int g_ttys[32], g_ttys_n;
bool our_terminal(const char* path) {
  struct stat want, st;
  if (RAW(newfstatat, AT_FDCWD, path, &want, 0) != 0) return true;  // (then the open fails)
  for (int i = 0; i < g_ttys_n; i++)
    if (RAW(fstat, g_ttys[i], &st) == 0 && st.st_nlink && st.st_ino == want.st_ino && st.st_dev == want.st_dev) return true;
  return false;
}
void made_terminal(int master) {
  unsigned n;
  char p[32];
  if (RAW(ioctl, master, TIOCGPTN, &n) != 0) return;
  snprintf(p, sizeof(p), "/dev/pts/%u", n);
  int fd = static_cast<int>(RAW(openat, AT_FDCWD, p, O_PATH | O_CLOEXEC, 0)), i = 0;
  if (fd < 0) return;
  struct stat st;
  while (i < g_ttys_n && RAW(fstat, g_ttys[i], &st) == 0 && st.st_nlink) i++;
  if (i == 32) i = 0;
  if (i < g_ttys_n) RAW(close, g_ttys[i]); else g_ttys_n++;
  g_ttys[i] = fd;
}

// The name of the terminal that the asker's session has
bool terminal(char* out, size_t n) {
  char p[48], b[512];
  snprintf(p, sizeof(p), "/proc/%d/stat", H->from);
  int fd = static_cast<int>(RAW(openat, AT_FDCWD, p, O_RDONLY | O_CLOEXEC, 0));
  if (fd < 0) return false;
  long k = RAW(read, fd, b, sizeof(b) - 1);
  RAW(close, fd);
  b[k > 0 ? k : 0] = '\0';
  const char* c = strrchr(b, ')');  // (a name may have spaces) state ppid group session tty
  int dev;
  if (!c || sscanf(c + 1, " %*c %*d %*d %*d %d", &dev) != 1 || !dev) return false;
  unsigned major = (static_cast<unsigned>(dev) >> 8) & 0xfff, minor = (dev & 0xff) | ((static_cast<unsigned>(dev) >> 12) & 0xfff00);
  if (major < 136 || major > 143) return false;
  snprintf(out, n, "/dev/pts/%u", (major - 136) * 256 + minor);
  return true;
}

// A socket by an abstract name. Anyone may have taken a name, so whose it is counts.
int make_abstract(Op op, const char* name, size_t n, int type, int* fd) {
  struct sockaddr_un a = {};
  a.sun_family = AF_UNIX;
  if (n == 0 || n > sizeof(a.sun_path) - 1) return EINVAL;
  memcpy(a.sun_path + 1, name, n);
  // the names of native mode's own programs
  static const char* const kTaken[] = {"ndisplay", "nscreen", "nphone", "nsensors", "nupdate", "nkeys", "ninput"};
  if (op == BIND)
    for (const char* k : kTaken)
      if (strlen(k) == n && memcmp(k, name, n) == 0) return EADDRINUSE;
  int s = static_cast<int>(RAW(socket, AF_UNIX, type | SOCK_CLOEXEC, 0));
  if (s < 0) return errno;
  socklen_t len = static_cast<socklen_t>(offsetof(struct sockaddr_un, sun_path) + 1 + n);
  int e = 0;
  if ((op == BIND ? RAW(bind, s, &a, len) : RAW(connect, s, &a, len)) != 0) {
    e = errno;
  } else if (op == CONNECT) {
    struct ucred c = {};
    socklen_t cl = sizeof(c);
    if (RAW(getsockopt, s, SOL_SOCKET, SO_PEERCRED, &c, &cl) != 0 || !ours(c.pid)) e = ECONNREFUSED;
  }
  if (e) RAW(close, s); else *fd = s;
  return e;
}

// Log packets: the app's end carries whole packets; ours goes on to the log.
struct Relay { int from, to; pid_t pid; };
Relay g_relay[16];
int g_relays;

int relay(int* fd) {
  int pair[2];
  if (g_relays == 16) {  // the oldest goes
    RAW(close, g_relay[0].from), RAW(close, g_relay[0].to);
    memmove(g_relay, g_relay + 1, sizeof(g_relay) - sizeof(g_relay[0]));
    g_relays--;
  }
  if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair) != 0) return errno;
  g_relay[g_relays++] = {pair[0], *fd, H->from};
  *fd = pair[1];
  return 0;
}

// A named pipe waits for its other end to be opened, which may be the next request: a
// process of its own does that one.
bool g_apart;
bool go_apart() {  // true: the other process has it now
  pid_t me = static_cast<pid_t>(RAW(getpid)), p = fork();
  if (p != 0) return p > 0;
  g_apart = true;
  prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0);
  if (RAW(getppid) != me) _exit(0);
  return false;
}
constexpr long kLater = -2;

// Does one request. Returns the answer; *fd: an fd that goes with it.
long serve(const Ask& q, const char* p1, const char* p2, const char* value, const int* fds, int* fd,
           uint32_t* out_len) {
  int n = 0, dir1 = AT_FDCWD, dir2 = AT_FDCWD, extra = -1, cwd = -1;
  if (q.fds & DIR1) dir1 = fds[n++];
  if (q.fds & DIR2) dir2 = fds[n++];
  if (q.fds & EXTRA) extra = fds[n++];
  struct Close { int& fd; ~Close() { if (fd >= 0) RAW(close, fd); } } close_cwd{cwd};
  bool rel1 = p1 && *p1 && *p1 != '/', rel2 = p2 && *p2 != '/' && (q.op == LINK || q.op == RENAME);
  if ((rel1 && !(q.fds & DIR1)) || (rel2 && !(q.fds & DIR2))) {
    char c[32];
    snprintf(c, sizeof(c), "/proc/%d/cwd", H->from);
    cwd = static_cast<int>(RAW(openat, AT_FDCWD, c, O_PATH | O_DIRECTORY | O_CLOEXEC, 0));
    if (cwd < 0) return errno = EACCES, -1;
    if (rel1 && !(q.fds & DIR1)) dir1 = cwd;
    if (rel2 && !(q.fds & DIR2)) dir2 = cwd;
  }
  if (q.op == KILL)
    return signal_ours(static_cast<pid_t>(q.a[0]), static_cast<int>(q.a[1]), static_cast<pid_t>(q.a[2]));
  if (!p1 && (q.op == BIND || q.op == CONNECT)) {
    int e = make_abstract(static_cast<Op>(q.op), value, q.len3, static_cast<int>(q.a[0]), fd);
    return e ? (errno = e, -1) : 0;
  }
  if (!p1 && !(q.fds & DIR1)) return errno = EFAULT, -1;
  size_t room = q.len3 < sizeof(H->out) ? q.len3 : sizeof(H->out);
  int flags = static_cast<int>(q.a[0]);

  bool follow = true;
  switch (q.op) {
    case OPEN: follow = !(flags & O_NOFOLLOW) && !((flags & O_CREAT) && (flags & O_EXCL)); break;
    case STAT: case STATX: case CHOWN: case UTIMENS: follow = !(flags & AT_SYMLINK_NOFOLLOW); break;
    case LINK: follow = flags & AT_SYMLINK_FOLLOW; break;
    case MKDIR: case MKNOD: case READLINK: case RENAME: case SYMLINK: case UNLINK: case BIND: follow = false; break;
    case SETXATTR: follow = q.a[1]; break;
    case GETXATTR: case LISTXATTR: case REMOVEXATTR: follow = q.a[0]; break;
    case WATCH: follow = !(q.a[0] & IN_DONT_FOLLOW); break;
    default: break;
  }
  Place at;
  char tty[32];
  if (q.op == OPEN && p1 && strcmp(p1, "/dev/tty") == 0) {  // the asker's, not ours
    if (!terminal(tty, sizeof(tty))) return errno = ENXIO, -1;
    p1 = tty;
  }
  if (q.op == OPEN) flags |= O_NOCTTY;
  int e = find(&at, 0, dir1, p1, follow);
  if (e) return errno = e, -1;
#define NEED(right) do { if ((e = allow(at, right)) != 0) return errno = e, -1; } while (0)
  // the thing open at `parent` itself, for calls that want a name
#define NAMED() do { if (!at.name[0]) return errno = (q.op == MKDIR ? EEXIST : EBUSY), -1; } while (0)
  const int empty = at.name[0] ? 0 : AT_EMPTY_PATH;
  const int nofollow = at.magic ? 0 : AT_SYMLINK_NOFOLLOW;

  switch (q.op) {
    case OPEN: {
      bool writes = (flags & O_ACCMODE) != O_RDONLY || (flags & (O_CREAT | O_TRUNC));
#ifdef O_TMPFILE
      writes = writes || (flags & O_TMPFILE) == O_TMPFILE;
#endif
      // libselinux has every app's new context checked by writing it here (zygote, right
      // after setresuid()). The file is all processes', so the app gets none to keep.
      if (writes && !(flags & O_PATH) && strncmp(at.canon, H->root, H->root_len) == 0 &&
          strcmp(at.canon + H->root_len, "/sys/fs/selinux/context") == 0) {
        long n = RAW(openat, AT_FDCWD, "/dev/null", (flags & O_ACCMODE) | O_CLOEXEC, 0);
        if (n < 0) return -1;
        *fd = static_cast<int>(n);
        return 0;
      }
      NEED((flags & O_PATH) ? LOOK : writes ? WRITE : READ);
      if (strncmp(at.canon, "/dev/pts/", 9) == 0 && at.canon[9] >= '0' && at.canon[9] <= '9' && !our_terminal(at.canon))
        return errno = EACCES, -1;
      long r;
      struct stat st;
      if (!(flags & (O_PATH | O_NONBLOCK)) && at.name[0] &&
          RAW(newfstatat, at.parent, at.name, &st, nofollow) == 0 && S_ISFIFO(st.st_mode) && go_apart())
        return kLater;
      if (at.name[0]) {
        r = RAW(openat, at.parent, at.name, flags | O_CLOEXEC | (at.magic ? 0 : O_NOFOLLOW), static_cast<int>(q.a[1]));
      } else {  // a folder (or, by an empty path, nothing openat() takes)
        r = RAW(openat, at.parent, ".", flags | O_CLOEXEC, static_cast<int>(q.a[1]));
      }
      if (r < 0) return -1;
      if (strcmp(at.canon, "/dev/ptmx") == 0 || strcmp(at.canon, "/dev/pts/ptmx") == 0) made_terminal(static_cast<int>(r));
      *fd = static_cast<int>(r);
      return 0;
    }
    case ACCESS:
      NEED(LOOK);
      // (a socket it may connect to can be written to)
      if ((flags & W_OK) && !(strncmp(at.canon, H->root, H->root_len) == 0 && known_socket(at.canon + H->root_len)))
        NEED(WRITE);
      if (at.magic || !at.name[0]) return RAW(faccessat, AT_FDCWD, by_path(at), flags);
      return RAW(faccessat, at.parent, at.name, flags);
    case CHMOD:
      NEED(WRITE);
      if (!p1 && !at.name[0]) return RAW(fchmod, dir1, static_cast<mode_t>(q.a[0]));
      return RAW(fchmodat, AT_FDCWD, by_path(at), static_cast<mode_t>(q.a[0]) & 07777);
    case CHOWN:
      NEED(WRITE);
      return RAW(fchownat, at.parent, at.name, static_cast<uid_t>(q.a[0]), static_cast<gid_t>(q.a[1]),
                 nofollow | empty);
    case STAT:
      if (!at.magic) NEED(LOOK);  // (what it has open it can look at: fstat())
      if (room < sizeof(struct stat)) return errno = EFAULT, -1;
      *out_len = sizeof(struct stat);
      return RAW(newfstatat, at.parent, at.name, H->out, nofollow | empty);
    case STATX:
      if (!at.magic) NEED(LOOK);  // (what it has open it can look at: fstat())
      if (room < sizeof(struct statx)) return errno = EFAULT, -1;
      *out_len = sizeof(struct statx);
      return RAW(statx, at.parent, at.name, nofollow | empty | (flags & AT_STATX_SYNC_TYPE),
                 static_cast<unsigned>(q.a[1]), H->out);
    case LINK: case RENAME: {
      NEED(WRITE);  // (to link to what one may only read is to get hold of it)
      NAMED();
      Place to;
      if ((e = find(&to, 1, dir2, p2, false)) != 0) return errno = e, -1;
      if (!to.name[0]) return errno = EEXIST, -1;
      if ((e = allow(to, WRITE)) != 0) return errno = e, -1;
      if (q.op == LINK) return at.magic ? (errno = EACCES, -1) : RAW(linkat, at.parent, at.name, to.parent, to.name, 0);
      return RAW(renameat2, at.parent, at.name, to.parent, to.name, static_cast<unsigned>(q.a[0]));
    }
    case MKDIR:
      // (what's there already is there, allowed or not: programs make their whole path)
      if (at.name[0] && allow(at, LOOK) == 0 && RAW(faccessat, at.parent, at.name, F_OK) == 0) return errno = EEXIST, -1;
      NAMED();
      NEED(WRITE);
      return RAW(mkdirat, at.parent, at.name, static_cast<mode_t>(q.a[0]));
    case MKNOD:
      NEED(WRITE);
      NAMED();
      if (!S_ISREG(q.a[0]) && !S_ISFIFO(q.a[0]) && (q.a[0] & S_IFMT)) return errno = EPERM, -1;
      return RAW(mknodat, at.parent, at.name, static_cast<mode_t>(q.a[0]), 0);
    case READLINK: {
      NEED(LOOK);
      long r = RAW(readlinkat, at.parent, at.name, H->out, room);
      if (r > 0) *out_len = static_cast<uint32_t>(r);
      return r;
    }
    case SYMLINK:
      NEED(WRITE);
      NAMED();
      return RAW(symlinkat, p2, at.parent, at.name);
    case UNLINK:
      NEED(WRITE);
      NAMED();
      return RAW(unlinkat, at.parent, at.name, flags);
    case UTIMENS: {
      NEED(WRITE);
      const void* t = q.len3 == 2 * sizeof(struct timespec) ? value : nullptr;
      if (!p1) return RAW(utimensat, dir1, nullptr, t, 0);
      if (!at.name[0] || at.magic) return RAW(utimensat, AT_FDCWD, by_path(at), t, 0);
      return RAW(utimensat, at.parent, at.name, t, AT_SYMLINK_NOFOLLOW);
    }
    case TRUNCATE:
      NEED(WRITE);
      return RAW(truncate, by_path(at), static_cast<off_t>(q.a[0]));
    case STATFS:
      NEED(LOOK);
      if (room < sizeof(struct statfs)) return errno = EFAULT, -1;
      *out_len = sizeof(struct statfs);
      return RAW(statfs, by_path(at), H->out);
    case CHDIR: {
      NEED(LOOK);
      long r = RAW(openat, at.parent, at.name[0] ? at.name : ".", O_PATH | O_DIRECTORY | O_CLOEXEC | (at.magic ? 0 : O_NOFOLLOW), 0);
      if (r < 0) return -1;
      *fd = static_cast<int>(r);
      return 0;
    }
    case SETXATTR:
      NEED(WRITE);
      if (!p1) return RAW(fsetxattr, dir1, p2, value, q.len3, flags);
      return RAW(setxattr, by_path(at), p2, value, q.len3, flags);
    case REMOVEXATTR:
      NEED(WRITE);
      if (!p1) return RAW(fremovexattr, dir1, p2);
      return RAW(removexattr, by_path(at), p2);
    case GETXATTR: case LISTXATTR: {
      NEED(LOOK);
      long r = q.op == GETXATTR ? RAW(getxattr, by_path(at), p2, H->out, room) : RAW(listxattr, by_path(at), H->out, room);
      if (r > 0 && room) *out_len = static_cast<uint32_t>(r);
      return r;
    }
    case WATCH:
      NEED(READ);
      return RAW(inotify_add_watch, extra, by_path(at), static_cast<uint32_t>(q.a[0]));
    case BIND: case CONNECT: {
      NAMED();
      int s = -1;
      if ((e = make_socket(static_cast<Op>(q.op), at, static_cast<int>(q.a[0]), &s)) != 0) return errno = e, -1;
      const char* p = at.canon + H->root_len;
      if (q.op == CONNECT && strcmp(p, "/dev/socket/logdw") == 0 && (e = relay(&s)) != 0) {
        RAW(close, s);
        return errno = e, -1;
      }
      *fd = s;
      return 0;
    }
    default:
      return errno = ENOSYS, -1;
  }
#undef NEED
#undef NAMED
}

// For the saved log: each thing refused once, the first of them. (An app that breaks in
// the box mostly does so for one of these.)
void said_no(const char* call, const char* what) {
  if (strncmp(what, H->root, H->root_len) == 0) what += H->root_len;
  // (libc tries every kind of property as the app starts; most aren't for apps)
  if (strncmp(what, "/dev/__properties__/", 20) == 0) return;
  static uint32_t seen[48];
  static int n;
  uint32_t h = 5381;
  for (const char* c = what; *c; c++) h = h * 33 + static_cast<unsigned char>(*c);
  for (int i = 0; i < n; i++) if (seen[i] == h) return;
  if (n == 48) return;
  seen[n++] = h;
  char line[512];
  int k = snprintf(line, sizeof(line) - 1, "%.100s %s %.380s", H->packages ? H->package[0] : NBOX_ISOLATED, call, what);
  if (k > static_cast<int>(sizeof(line)) - 2) k = sizeof(line) - 2;
  for (int i = 0; i < k; i++) if (static_cast<unsigned char>(line[i]) < ' ') line[i] = '?';
  line[k++] = '\n';
  int dir = static_cast<int>(RAW(openat, AT_FDCWD, H->root, O_PATH | O_DIRECTORY | O_CLOEXEC, 0));
  int fd = static_cast<int>(RAW(openat, dir, &NBOX_SAID_NO[1], O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600));
  if (dir >= 0) RAW(close, dir);
  if (fd < 0) return;
  struct stat st;
  if (RAW(fstat, fd, &st) == 0 && st.st_size < (256 << 10) && RAW(write, fd, line, k) < 0) {}
  RAW(close, fd);
}

bool one(int sock) {
  struct iovec v = {H->in, sizeof(H->in)};
  alignas(struct cmsghdr) char ctl[CMSG_SPACE(4 * sizeof(int)) + CMSG_SPACE(sizeof(struct ucred))];
  struct msghdr m = {};
  m.msg_iov = &v, m.msg_iovlen = 1, m.msg_control = ctl, m.msg_controllen = sizeof(ctl);
  ssize_t n = recvmsg(sock, &m, MSG_CMSG_CLOEXEC);
  if (n == 0) return false;  // the app, and all it started, are gone
  if (n < 0) return errno == EINTR || errno == EAGAIN;
  int fds[4], nfds = 0;
  H->from = 0;
  for (struct cmsghdr* h = CMSG_FIRSTHDR(&m); h; h = CMSG_NXTHDR(&m, h)) {
    if (h->cmsg_level != SOL_SOCKET) continue;
    if (h->cmsg_type == SCM_RIGHTS) {
      nfds = static_cast<int>((h->cmsg_len - CMSG_LEN(0)) / sizeof(int));
      if (nfds > 4) nfds = 4;
      memcpy(fds, CMSG_DATA(h), nfds * sizeof(int));
    } else if (h->cmsg_type == SCM_CREDENTIALS) {
      struct ucred c;
      memcpy(&c, CMSG_DATA(h), sizeof(c));
      H->from = c.pid;
    }
  }
  Ask q = {};
  bool ok = n >= static_cast<ssize_t>(sizeof(q)) && nfds > 0 && H->from > 0 && !(m.msg_flags & (MSG_TRUNC | MSG_CTRUNC));
  if (ok) {
    memcpy(&q, H->in, sizeof(q));
    size_t left = static_cast<size_t>(n) - sizeof(q);
    char* p = H->in + sizeof(q);
    // the strings are where it says, and end
    ok = q.len1 <= PATH_MAX && q.len2 <= PATH_MAX && q.len1 + static_cast<size_t>(q.len2) <= left &&
         (!q.len1 || !p[q.len1 - 1]) && (!q.len2 || !p[q.len1 + q.len2 - 1]) &&
         nfds == 1 + !!(q.fds & DIR1) + !!(q.fds & DIR2) + !!(q.fds & EXTRA);
    size_t vlen = ok ? left - q.len1 - q.len2 : 0;
    bool has_value = q.op == SETXATTR || q.op == UTIMENS || q.op == BIND || q.op == CONNECT;
    ok = ok && vlen == (has_value ? q.len3 : 0);
  }
  if (ok) {
    H->tid = q.tid;
    H->canon[0][0] = '\0';
    const char* p1 = q.len1 ? H->in + sizeof(q) : nullptr;
    const char* p2 = q.len2 ? H->in + sizeof(q) + q.len1 : nullptr;
    bool needs2 = q.op == LINK || q.op == RENAME || q.op == SYMLINK || q.op == SETXATTR || q.op == GETXATTR || q.op == REMOVEXATTR;
    int fd = -1;
    Answer a = {};
    errno = 0;
    if (needs2 && !p2) a.ret = -1, errno = EFAULT;
    else a.ret = serve(q, p1, p2, H->in + sizeof(q) + q.len1 + q.len2, fds + 1, &fd, &a.len);
    if (a.ret == kLater) {
      for (int i = 0; i < nfds; i++) RAW(close, fds[i]);
      return true;
    }
    if (a.ret == -1) a.err = errno, a.len = 0;
    if (a.err == NBOX_REFUSED) a.err = EIO;
    if (a.err == EACCES && p1)
      said_no(q.op == OPEN ? (q.a[0] & O_ACCMODE) ? "write" : "open" : q.op == CONNECT ? "connect" : "use",
              *p1 == '/' || !H->canon[0][0] ? p1 : H->canon[0]);
    struct iovec w[2] = {{&a, sizeof(a)}, {H->out, a.len}};
    struct msghdr r = {};
    r.msg_iov = w, r.msg_iovlen = 2;
    alignas(struct cmsghdr) char rc[CMSG_SPACE(sizeof(int))] = {};
    if (fd >= 0) {
      r.msg_control = rc, r.msg_controllen = sizeof(rc);
      struct cmsghdr* h = CMSG_FIRSTHDR(&r);
      h->cmsg_level = SOL_SOCKET, h->cmsg_type = SCM_RIGHTS, h->cmsg_len = CMSG_LEN(sizeof(int));
      memcpy(CMSG_DATA(h), &fd, sizeof(int));
    }
    sendmsg(fds[0], &r, MSG_NOSIGNAL | MSG_DONTWAIT);
    if (g_apart) _exit(0);
    if (fd >= 0) RAW(close, fd);
  }
  for (int i = 0; i < nfds; i++) RAW(close, fds[i]);
  return true;
}

[[noreturn]] void help(int sock) {
  prctl(PR_SET_NAME, "nbox", 0, 0, 0);
  prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
  setsid();  // not in the app's group: what ends that isn't for us
  signal(SIGCHLD, SIG_IGN);  // (go_apart()'s)
  // nothing of the app's stays open here
  for (int fd = 0; fd < 4096; fd++) if (fd != sock) RAW(close, fd);
  RAW(openat, AT_FDCWD, "/dev/null", O_RDWR, 0), RAW(dup3, 0, 1, 0), RAW(dup3, 0, 2, 0);
  for (;;) {
    struct pollfd p[17] = {{sock, POLLIN, 0}};
    for (int i = 0; i < g_relays; i++) p[1 + i] = {g_relay[i].from, POLLIN, 0};
    int n = g_relays;
    if (poll(p, 1 + n, -1) < 0) continue;
    for (int i = n - 1; i >= 0; i--) {
      if (!p[1 + i].revents) continue;
      ssize_t k = recv(g_relay[i].from, H->out, sizeof(H->out), MSG_DONTWAIT);
      if (k > 0) {
        char magic[4];
        memcpy(magic, NBOX_LOG_MAGIC, 4);
        struct iovec v[3] = {{magic, 4}, {&g_relay[i].pid, sizeof(pid_t)}, {H->out, static_cast<size_t>(k)}};
        struct msghdr m = {};
        m.msg_iov = v, m.msg_iovlen = 3;
        sendmsg(g_relay[i].to, &m, MSG_NOSIGNAL | MSG_DONTWAIT);
      } else if (k == 0 || errno != EAGAIN) {
        RAW(close, g_relay[i].from), RAW(close, g_relay[i].to);
        g_relay[i] = g_relay[--g_relays];
      }
    }
    if (p[0].revents && !one(sock)) _exit(0);
  }
}

// ------------------------------------------------------------------ the filter

#define IS(nr) BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, static_cast<uint32_t>(nr), 0, 1)
#define SAY(e) BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | (e))
#define HELP(nr) IS(nr), SAY(NBOX_REFUSED)
#define NEVER(nr) IS(nr), SAY(EPERM)
#define ARG0 BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args))
#define ONLY0(nr, v, e)                                                                 \
  BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, nr, 0, 4), ARG0,                                \
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, static_cast<uint32_t>(v), 0, 1),            \
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW), SAY(e)

int shut() {
  const uint32_t me = static_cast<uint32_t>(RAW(getpid));
  static struct sock_filter f[] = {
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NBOX_ARCH, 1, 0), SAY(EPERM),
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
#if defined(__x86_64__)
      BPF_JUMP(BPF_JMP | BPF_JGE | BPF_K, 0x40000000, 0, 1), SAY(EPERM),  // x32
      HELP(__NR_open), HELP(__NR_stat), HELP(__NR_lstat), HELP(__NR_access),
#endif
      HELP(__NR_openat), HELP(__NR_faccessat), HELP(439 /* faccessat2 */), HELP(437 /* openat2 */),
      HELP(__NR_fchmodat), HELP(452 /* fchmodat2 */), HELP(__NR_fchmod), HELP(__NR_fchownat), HELP(__NR_fchown),
      HELP(__NR_newfstatat), HELP(__NR_statx), HELP(__NR_linkat), HELP(__NR_mkdirat), HELP(__NR_mknodat),
      HELP(__NR_readlinkat), HELP(__NR_renameat), HELP(__NR_renameat2), HELP(__NR_symlinkat), HELP(__NR_unlinkat),
      HELP(__NR_utimensat), HELP(__NR_truncate), HELP(__NR_statfs), HELP(__NR_chdir), HELP(__NR_setxattr),
      HELP(__NR_lsetxattr), HELP(__NR_fsetxattr), HELP(__NR_getxattr), HELP(__NR_lgetxattr), HELP(__NR_listxattr),
      HELP(__NR_llistxattr), HELP(__NR_removexattr), HELP(__NR_lremovexattr), HELP(__NR_fremovexattr),
      HELP(__NR_inotify_add_watch),
      NEVER(__NR_name_to_handle_at), NEVER(__NR_open_by_handle_at), NEVER(__NR_mount), NEVER(__NR_umount2),
      NEVER(__NR_pivot_root), NEVER(__NR_chroot), NEVER(428), NEVER(429), NEVER(430), NEVER(431), NEVER(432),
      NEVER(433), NEVER(442), NEVER(__NR_swapon), NEVER(__NR_acct), NEVER(__NR_quotactl),
      NEVER(463), NEVER(464), NEVER(465), NEVER(466),  // setxattrat and its like
      NEVER(467), NEVER(468), NEVER(469),  // open_tree_attr, file_getattr, file_setattr
      // other programs
      NEVER(__NR_ptrace), NEVER(__NR_process_vm_writev), NEVER(__NR_tkill),
      NEVER(434 /* pidfd_open */), NEVER(438 /* pidfd_getfd */), NEVER(424 /* pidfd_send_signal */),
      NEVER(440 /* process_madvise */), NEVER(448 /* process_mrelease */), NEVER(__NR_kcmp),
      NEVER(__NR_perf_event_open), NEVER(__NR_bpf), NEVER(__NR_unshare), NEVER(__NR_setns),
      NEVER(425), NEVER(426), NEVER(427),  // io_uring: calls the filter doesn't see
      NEVER(__NR_add_key), NEVER(__NR_request_key), NEVER(__NR_keyctl), NEVER(__NR_migrate_pages),
      NEVER(__NR_move_pages), NEVER(__NR_mq_open), NEVER(__NR_mq_unlink), NEVER(__NR_shmget), NEVER(__NR_shmat),
      NEVER(__NR_msgget), NEVER(__NR_semget),
      ONLY0(__NR_kill, 0, NBOX_REFUSED), ONLY0(__NR_tgkill, 0, NBOX_REFUSED), ONLY0(__NR_rt_sigqueueinfo, 0, EPERM),
      ONLY0(__NR_rt_tgsigqueueinfo, 0, NBOX_REFUSED), ONLY0(__NR_prlimit64, 0, EPERM),
      ONLY0(__NR_process_vm_readv, 0, EPERM),  // (how a stack is read safely: one's own)
      // local sockets by name; a pair may not be of datagrams (those go to any name too)
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_socket, 0, 4), ARG0,
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AF_UNIX, 0, 1), SAY(NBOX_REFUSED), BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
      BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_socketpair, 0, 5),
      BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, args) + 8),
      BPF_STMT(BPF_ALU | BPF_AND | BPF_K, 0xf), BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SOCK_DGRAM, 0, 1), SAY(EPERM),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
      BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)};
  constexpr size_t n = sizeof(f) / sizeof(f[0]);
  // signals only to itself (pid 0 is its group: everyone's here)
  const uint32_t signals[] = {__NR_process_vm_readv, __NR_kill, __NR_tgkill, __NR_rt_sigqueueinfo, __NR_rt_tgsigqueueinfo};
  for (size_t i = 0; i + 2 < n; i++)
    for (uint32_t s : signals)
      if (f[i].code == (BPF_JMP | BPF_JEQ | BPF_K) && f[i].k == s && f[i].jf == 4) f[i + 2].k = me;
  struct sock_fprog p = {n, f};
  if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return -1;
  long r = RAW(seccomp, 1 /* SECCOMP_SET_MODE_FILTER */, 1 /* TSYNC */, &p);
  if (r == -1 && (errno == ENOSYS || errno == EINVAL) && RAW(seccomp, 1, 1, nullptr) == -1 &&
      errno != EFAULT && pretend()) {  // (a kernel that can answers EFAULT)
    return 0;
  }
  return static_cast<int>(r);
}

struct Who {
  char package[kMaxPackages][256];
  int n;
  int sdk;  // the Android version they're made for (the oldest of them)
};

// The lines of a file under root, each to `each` until that says true. -1: no such
// file (or none that can be read), else 0.
template <typename F>
int lines(int root, const char* path, F each) {
  static char buf[8192];
  int fd = static_cast<int>(RAW(openat, root, path + 1, O_RDONLY | O_CLOEXEC, 0));
  if (fd < 0) return -1;
  size_t have = 0;
  bool skip = false, done = false;
  ssize_t n;
  while (!done && (n = read(fd, buf + have, sizeof(buf) - 1 - have)) > 0) {
    have += static_cast<size_t>(n);
    buf[have] = '\0';
    char *line = buf, *nl;
    while (!done && (nl = strchr(line, '\n')) != nullptr) {
      *nl = '\0';
      if (!skip) done = each(line);
      skip = false;
      line = nl + 1;
    }
    have = strlen(line);
    memmove(buf, line, have + 1);
    if (have >= sizeof(buf) - 1) have = 0, skip = true;  // (not one of ours)
  }
  if (!done && !skip && have) each(buf);
  RAW(close, fd);
  return 0;
}

// Is `uid` to have a box? 1: yes, 0: no, -1: can't tell, kUnknown: no such app.
constexpr int kUnknown = -3;
// The apps that do: all but Android's own with more rights than apps have (signed with
// its key, or "privapp": Settings, Play services, the launcher...).
int who_is(uid_t uid, const char* root, Who* who) {
  who->n = 0;
  who->sdk = INT_MAX;
  uid_t app = uid % 100000;
  bool isolated = app >= 90000;
  if (!isolated && (app < 10000 || app >= 20000)) return 0;
  int dir = static_cast<int>(RAW(openat, AT_FDCWD, root, O_PATH | O_DIRECTORY | O_CLOEXEC, 0));
  if (dir < 0) return -1;
  int r = 0;
  if (RAW(faccessat, dir, &NBOX_ON[1], F_OK) == 0) {
    r = isolated;
    bool more = false;
    if (!isolated && lines(dir, NBOX_PACKAGES, [&](char* l) {
          // PACKAGE UID DEBUGGABLE FOLDER SEINFO GIDS ...
          char* f[5];
          int n = 0;
          for (char* p = l; p && n < 5; n++) {
            f[n] = p;
            if ((p = strchr(p, ' ')) != nullptr) *p++ = '\0';
          }
          if (n < 5 || strtoul(f[1], nullptr, 10) != app) return false;
          if (strncmp(f[4], "default:", 8) != 0 || strstr(f[4], ":privapp")) more = true;
          else if (!*f[0] || f[0][0] == '.' || strchr(f[0], '/') || strlen(f[0]) >= sizeof(who->package[0]) ||
                   who->n == kMaxPackages) more = true;
          else strcpy(who->package[who->n++], f[0]);
          const char* sdk = strstr(f[4], ":targetSdkVersion=");
          int v = sdk ? atoi(sdk + 18) : 0;
          if (v < who->sdk) who->sdk = v;
          return false;
        }) != 0) {
      r = -1;
    }
    if (who->n && !more) r = 1;
    if (r == 0 && !who->n && !more) r = kUnknown;
    if (r == 1) lines(dir, NBOX_EXCEPT, [&](char* l) {
        if (isolated) r = strcmp(l, NBOX_ISOLATED) != 0;
        for (int i = 0; i < who->n; i++) if (strcmp(l, who->package[i]) == 0) r = 0;
        return r == 0;
      });
  }
  RAW(close, dir);
  return r;
}

// What Android's own policy says of this app (npolicy wrote it down at the start): its
// context, and the properties it may read. Nothing of it, if that file isn't whole.
void policy(int root, const Who& who) {
  char domain[64] = "";
  int best = -1;
  size_t n = 1;
  bool whole = false, fits = true;
  strcpy(H->props, "\n");
  lines(root, NBOX_POLICY, [&](char* l) {
    if (strcmp(l, "end") == 0) return whole = true;
    char* a = strchr(l, ' ');
    if (!a) return false;
    *a++ = '\0';
    char* b = strchr(a, ' ');
    if (b) *b++ = '\0';
    // "isolated DOMAIN" and "sdk N DOMAIN" are first
    if (!b && who.n == 0 && strcmp(l, "isolated") == 0) {
      snprintf(domain, sizeof(domain), "%s", a);
    } else if (b && who.n && strcmp(l, "sdk") == 0) {
      int v = atoi(a);
      if (v <= who.sdk && v > best) best = v, snprintf(domain, sizeof(domain), "%s", b);
    } else if (b && strcmp(a, "read") == 0 && strcmp(l, domain) == 0) {
      size_t k = strlen(b);
      if (n + k + 2 > sizeof(H->props)) return fits = false, false;
      memcpy(H->props + n, b, k);
      n += k;
      H->props[n++] = '\n', H->props[n] = '\0';
    }
    return false;
  });
  if (!whole || !fits || !*domain) return;
  unsigned app = H->uid % 100000 % 10000, user = H->uid / 100000;
  if (who.n && who.sdk >= 28)
    snprintf(H->context, sizeof(H->context), "u:r:%s:s0:c%u,c%u,c%u,c%u", domain, app & 0xff, 256 + (app >> 8),
             512 + (user & 0xff), 768 + (user >> 8));
  else
    snprintf(H->context, sizeof(H->context), "u:r:%s:s0:c%u,c%u", domain, 512 + (user & 0xff), 768 + (user >> 8));
}

}  // namespace

int nbx_enter(uid_t uid, const char* root) {
  static Who who;  // (one thread: zygote's new process)
  // (an app's own zygote: what it starts is in its box as it is)
  struct stat there;
  if (RAW(fstat, NBOX_FD, &there) == 0 && S_ISSOCK(there.st_mode) && RAW(prctl, PR_GET_NO_NEW_PRIVS, 0, 0, 0, 0) == 1) return 1;
  int l = who_is(uid, root, &who);
  // Android may write its list a moment after it installed an app
  for (int i = 0; l == kUnknown && i < 30; i++) usleep(100000), l = who_is(uid, root, &who);
  if (l == kUnknown) return -1;
  if (l <= 0) return l;
  int pair[2];
  if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, pair) != 0) return -1;
  int on = 1;
  if (setsockopt(pair[0], SOL_SOCKET, SO_PASSCRED, &on, sizeof(on)) != 0) return -1;
  struct stat end;
  if (RAW(fstat, pair[1], &end) != 0) return -1;
  // Not the app's child: it would see it end, or wait for it.
  pid_t mid = fork();
  if (mid < 0) return -1;
  if (mid == 0) {
    pid_t p = fork();
    if (p != 0) _exit(p < 0);
    static Helper h;
    H = &h;
    memcpy(h.package, who.package, sizeof(h.package));
    h.packages = who.n;
    h.box = end.st_ino;
    h.uid = uid;
    int fd = static_cast<int>(RAW(openat, AT_FDCWD, root, O_PATH | O_DIRECTORY | O_CLOEXEC, 0));
    if (fd < 0 || fd_name(fd, h.root, sizeof(h.root)) != 0) _exit(1);
    h.root_len = strlen(h.root);
    policy(fd, who);
    help(pair[0]);
  }
  RAW(close, pair[0]);
  int st = 0;
  while (waitpid(mid, &st, 0) < 0) if (errno != EINTR) return -1;
  if (st != 0) return -1;
  // The app's end where both copies of libc look for it; it outlives an exec. Not
  // before the helper is there: fork() runs code of libc's that opens files.
  if (RAW(dup3, pair[1], NBOX_FD, 0) != NBOX_FD) return -1;
  RAW(close, pair[1]);
  return shut() == 0 ? 1 : -1;
}
#else
int nbx_enter(uid_t, const char*) { return 0; }
#endif
#endif  // __LP64__
