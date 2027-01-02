/* Whole messages over nvideo's socket (see nvideo_proto.h). */
#pragma once

#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

#include "nvideo_proto.h"

static inline bool nv_write(int s, const void* data, size_t n) {
  const char* p = static_cast<const char*>(data);
  while (n) {
    ssize_t w = send(s, p, n, MSG_NOSIGNAL);
    if (w < 0 && errno == EINTR) continue;
    if (w <= 0) return false;
    p += w;
    n -= static_cast<size_t>(w);
  }
  return true;
}

static inline bool nv_read(int s, void* data, size_t n) {
  char* p = static_cast<char*>(data);
  while (n) {
    ssize_t r = recv(s, p, n, 0);
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) return false;
    p += r;
    n -= static_cast<size_t>(r);
  }
  return true;
}

// The message, `m.size` bytes of `data`, and `fd` unless it is -1.
static inline bool nv_send(int s, nv_msg m, const void* data = nullptr, int fd = -1) {
  m.magic = NVIDEO_MAGIC;
  struct iovec iov = {&m, sizeof(m)};
  alignas(struct cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
  struct msghdr h = {};
  h.msg_iov = &iov;
  h.msg_iovlen = 1;
  if (fd >= 0) {
    h.msg_control = control;
    h.msg_controllen = sizeof(control);
    struct cmsghdr* c = CMSG_FIRSTHDR(&h);
    c->cmsg_level = SOL_SOCKET;
    c->cmsg_type = SCM_RIGHTS;
    c->cmsg_len = CMSG_LEN(sizeof(int));
    memcpy(CMSG_DATA(c), &fd, sizeof(int));
  }
  ssize_t w;
  do {
    w = sendmsg(s, &h, MSG_NOSIGNAL);
  } while (w < 0 && errno == EINTR);
  if (w <= 0) return false;
  if (!nv_write(s, reinterpret_cast<char*>(&m) + w, sizeof(m) - static_cast<size_t>(w))) return false;
  return !m.size || nv_write(s, data, m.size);
}

// The next message; its bytes are still to be read. *fd: the one it brought, or -1.
static inline bool nv_recv(int s, nv_msg* m, int* fd = nullptr) {
  if (fd) *fd = -1;
  struct iovec iov = {m, sizeof(*m)};
  alignas(struct cmsghdr) char control[CMSG_SPACE(sizeof(int))] = {};
  struct msghdr h = {};
  h.msg_iov = &iov;
  h.msg_iovlen = 1;
  h.msg_control = control;
  h.msg_controllen = sizeof(control);
  ssize_t r;
  do {
    r = recvmsg(s, &h, MSG_CMSG_CLOEXEC);
  } while (r < 0 && errno == EINTR);
  if (r <= 0) return false;
  int got = -1;
  for (struct cmsghdr* c = CMSG_FIRSTHDR(&h); c; c = CMSG_NXTHDR(&h, c))
    if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) memcpy(&got, CMSG_DATA(c), sizeof(int));
  bool ok = nv_read(s, reinterpret_cast<char*>(m) + r, sizeof(*m) - static_cast<size_t>(r)) &&
            m->magic == NVIDEO_MAGIC;
  if (got >= 0 && ok && fd) *fd = got;
  else if (got >= 0) close(got);
  return ok;
}
