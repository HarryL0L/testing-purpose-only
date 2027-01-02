// For a computer without DMA-BUF heaps (and /dev/dma_heap/system an ordinary
// file in the root): LD_PRELOADed, a memfd stands in for a buffer of the heap's.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>


int ioctl(int fd, int request, ...) {
  va_list a;
  va_start(a, request);
  void* arg = va_arg(a, void*);
  va_end(a);
  if ((unsigned)request == (unsigned)DMA_HEAP_IOCTL_ALLOC) {
    struct dma_heap_allocation_data* d = arg;
    int m = memfd_create("heap", MFD_CLOEXEC);
    if (m < 0 || ftruncate(m, d->len)) return -1;
    d->fd = m;
    return 0;
  }
  static int (*next)(int, int, ...);
  if (!next) next = (int (*)(int, int, ...))dlsym(RTLD_NEXT, "ioctl");
  return next(fd, request, arg);
}
