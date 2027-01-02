/*
 * nbox: one Android 17 app kept apart from the others (native_nbox.cpp).
 *
 * To the phone's kernel all of native mode is one user, so nothing stops an app
 * from opening another one's files, the host app's, or the phone's services. An
 * app in a box opens nothing by itself: a kernel filter (seccomp, which can't be
 * taken off) refuses every system call that takes a path, and its helper, a
 * process of its own started just before the filter, does those the app may do.
 *
 * nbx_<call> stands for __nrp_<call> in native_root.cpp: the kernel's answer, or
 * the helper's when the kernel says NBOX_REFUSED. libc and the linker (which has
 * its own copy of libc) need no common state for that, only the fd NBOX_FD.
 */
#pragma once

#include <linux/stat.h>
#include <stdint.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/types.h>
#include <time.h>

#define NBOX_FD 1000
#define NBOX_PRETEND_VAR "ANDROID_NATIVE_NBOX_PRETEND"
#define NBOX_REFUSED 133  // EHWPOISON: what the filter answers, and nothing else here does
// The switch: while this file is there, apps get a box (which ones: who_is()). In
// NBOX_EXCEPT, one a line, are the packages that don't, and maybe NBOX_ISOLATED for the
// processes without an app's rights (web pages'). No app in a box can write either.
#define NBOX_ON "/data/misc/nbox/on"
#define NBOX_EXCEPT "/data/misc/nbox/except"
#define NBOX_ISOLATED "(isolated)"
#define NBOX_PACKAGES "/data/system/packages.list"  // Android's own, of all installed apps
#define NBOX_POLICY "/data/misc/nbox/policy"  // what Android's SELinux policy lets apps do (npolicy)
#define NBOX_SAID_NO "/data/misc/nbox/refused"  // what helpers refused: "PACKAGE CALL PATH"
// A boxed app's log packets reach nlogd as the helper's: this, the app's pid, the packet.
#define NBOX_LOG_MAGIC "\xfenbx"

int nbx_openat(int, const char*, int, int);
int nbx_faccessat(int, const char*, int);
int nbx_fchmodat(int, const char*, mode_t);
int nbx_fchownat(int, const char*, uid_t, gid_t, int);
int nbx_fstatat64(int, const char*, struct stat*, int);
int nbx_linkat(int, const char*, int, const char*, int);
int nbx_mkdirat(int, const char*, mode_t);
int nbx_mknodat(int, const char*, mode_t, dev_t);
ssize_t nbx_readlinkat(int, const char*, char*, size_t);
int nbx_renameat2(int, const char*, int, const char*, unsigned);
int nbx_symlinkat(const char*, int, const char*);
int nbx_unlinkat(int, const char*, int);
int nbx_utimensat(int, const char*, const struct timespec*, int);
int nbx_truncate(const char*, off_t);
int nbx_statfs(const char*, struct statfs*);
int nbx_chdir(const char*);
int nbx_setxattr(const char*, const char*, const void*, size_t, int);
int nbx_lsetxattr(const char*, const char*, const void*, size_t, int);
int nbx_fsetxattr(int, const char*, const void*, size_t, int);
ssize_t nbx_getxattr(const char*, const char*, void*, size_t);
ssize_t nbx_lgetxattr(const char*, const char*, void*, size_t);
ssize_t nbx_listxattr(const char*, char*, size_t);
ssize_t nbx_llistxattr(const char*, char*, size_t);
int nbx_removexattr(const char*, const char*);
int nbx_lremovexattr(const char*, const char*);
int nbx_fremovexattr(int, const char*);
int nbx_fchmod(int, mode_t);
int nbx_statx(int, const char*, int, unsigned, struct statx*);
int nbx_inotify_add_watch(int, const char*, uint32_t);
int nbx_socket(int, int, int);
int nbx_bind(int, const struct sockaddr*, socklen_t);
int nbx_connect(int, const struct sockaddr*, socklen_t);
int nbx_close(int);
int nbx_kill(pid_t, int);
int nbx_tgkill(pid_t, pid_t, int);
// What libc's syscall() answers when the filter refused the call.
long nbx_syscall(long number, const long* a);

// native_root.cpp: the uid `pid` recorded for itself. False: none.
bool nr_recorded_uid(pid_t pid, uid_t* uid);

// Puts this process, for good, in the box of `uid`'s app if it's to have one.
// 1: in it, 0: it isn't, -1: it should be and isn't (it must not go on).
int nbx_enter(uid_t uid, const char* root);
