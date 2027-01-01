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
#define NBOX_REFUSED 133  // EHWPOISON: what the filter answers, and nothing else here does
// "UID PACKAGE" lines: the apps that get a box. No app in one can write it.
#define NBOX_LIST "/data/misc/nbox/apps"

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

// Puts this process, for good, in the box of `uid`'s app if the list has it.
// 1: in it, 0: not listed, -1: it should be and isn't (it must not go on).
int nbx_enter(uid_t uid, const char* root);
