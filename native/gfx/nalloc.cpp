/*
 * nalloc: android.hardware.graphics.allocator.IAllocator/default (V2) of
 * native mode. Every buffer is one fd (see nmem.h): a dma-buf from the
 * phone's ION system heap, which the GPU (Mali kbase, PanVK) can import, or
 * a memfd where there's no ION (a computer). SurfaceFlinger's screen buffers
 * come from the app if it gives them (nviewer.h). The mapper half is
 * mapper.native.so.
 */
#include <aidl/android/hardware/graphics/allocator/AllocationError.h>
#include <aidl/android/hardware/graphics/allocator/BnAllocator.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <android/log.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/system_properties.h>
#include <sys/un.h>
#include <unistd.h>

#include <atomic>
#include <mutex>

#include "nmem.h"
#include "nmem_format.h"
#include "nviewer.h"

using aidl::android::hardware::common::NativeHandle;
using aidl::android::hardware::graphics::allocator::AllocationError;
using aidl::android::hardware::graphics::allocator::AllocationResult;
using aidl::android::hardware::graphics::allocator::BnAllocator;
using aidl::android::hardware::graphics::allocator::BufferDescriptorInfo;

#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "nalloc", __VA_ARGS__)

namespace {

std::atomic<uint64_t> g_next_id{1};

ndk::ScopedAStatus Error(AllocationError e) {
  return ndk::ScopedAStatus::fromServiceSpecificError(static_cast<int32_t>(e));
}

// ---- ION (kernels before dma-buf heaps; MediaTek's 4.19 on the phone) ----
// Heaps are listed with the 4.12+ query; MediaTek's ION allocates only with
// the older interface (a handle, then ION_IOC_SHARE for its dma-buf), so
// both are tried.
struct IonAllocData {  // 4.12+
  uint64_t len;
  uint32_t heap_id_mask;
  uint32_t flags;
  uint32_t fd;
  uint32_t unused;
};
struct IonAllocDataLegacy {
  size_t len;
  size_t align;
  unsigned int heap_id_mask;
  unsigned int flags;
  int handle;
};
struct IonFdData {
  int handle;
  int fd;
};
struct IonHandleData {
  int handle;
};
struct IonHeapData {
  char name[32];
  uint32_t type;
  uint32_t heap_id;
  uint32_t reserved0, reserved1, reserved2;
};
struct IonHeapQuery {
  uint32_t cnt;
  uint32_t reserved0;
  uint64_t heaps;
  uint32_t reserved1, reserved2;
};
#define ION_IOC_ALLOC _IOWR('I', 0, IonAllocData)
#define ION_IOC_HEAP_QUERY _IOWR('I', 8, IonHeapQuery)
#define ION_IOC_ALLOC_LEGACY _IOWR('I', 0, IonAllocDataLegacy)
#define ION_IOC_FREE_LEGACY _IOWR('I', 1, IonHandleData)
#define ION_IOC_SHARE_LEGACY _IOWR('I', 4, IonFdData)
constexpr uint32_t kIonHeapTypeSystem = 0;
constexpr uint32_t kIonFlagCached = 1;  // CPU access goes through the cache (the mapper syncs)

int g_ion = -2;  // -2: not opened yet, -1: none
uint32_t g_ion_heap_mask;
uint32_t g_ion_flags = kIonFlagCached;

// The heap: native.ion.heap (a name or an id) if set; otherwise MediaTek's
// multimedia heap (ion_mm_heap, which its gralloc uses for graphics: Mali's
// kbase didn't import system-heap buffers there), then the system heap.
// native.ion.cached=0 asks for uncached buffers. native.ion.heap=none: memfd.
void OpenIon() {
  char want[PROP_VALUE_MAX] = {}, cached[PROP_VALUE_MAX] = {};
  __system_property_get("native.ion.heap", want);
  __system_property_get("native.ion.cached", cached);
  if (strcmp(want, "none") == 0) {
    g_ion = -1;
    return;
  }
  if (strcmp(cached, "0") == 0) g_ion_flags = 0;
  g_ion = open("/dev/ion", O_RDONLY | O_CLOEXEC);
  if (g_ion < 0) return;
  g_ion_heap_mask = 1u << 0;  // the system heap's usual id
  IonHeapQuery q{};
  IonHeapData heaps[32] = {};
  int system_id = -1, mm_id = -1, wanted_id = -1;
  if (ioctl(g_ion, ION_IOC_HEAP_QUERY, &q) == 0 && q.cnt > 0) {
    q.cnt = q.cnt > 32 ? 32 : q.cnt;
    q.heaps = reinterpret_cast<uintptr_t>(heaps);
    if (ioctl(g_ion, ION_IOC_HEAP_QUERY, &q) == 0) {
      for (uint32_t i = 0; i < q.cnt; i++) {
        int id = static_cast<int>(heaps[i].heap_id);
        if (heaps[i].type == kIonHeapTypeSystem) system_id = id;
        if (strcmp(heaps[i].name, "ion_mm_heap") == 0) mm_id = id;
        if (want[0] && strcmp(heaps[i].name, want) == 0) wanted_id = id;
      }
    }
  }
  if (want[0] && wanted_id < 0) {
    char* end;
    long id = strtol(want, &end, 10);
    if (*end == '\0' && id >= 0 && id < 32) wanted_id = static_cast<int>(id);
  }
  int id = wanted_id >= 0 ? wanted_id : mm_id >= 0 ? mm_id : system_id >= 0 ? system_id : 0;
  g_ion_heap_mask = 1u << id;
  __android_log_print(ANDROID_LOG_INFO, "nalloc", "buffers from ION heap %d (%s)", id,
                      g_ion_flags ? "cached" : "uncached");
}

// A dma-buf of `size` bytes from ION's system heap, or -1.
int IonAlloc(uint64_t size) {
  static std::once_flag once;
  std::call_once(once, OpenIon);
  if (g_ion < 0) return -1;
  size = (size + 4095) & ~4095ull;
  IonAllocData a{size, g_ion_heap_mask, g_ion_flags, 0, 0};
  if (ioctl(g_ion, ION_IOC_ALLOC, &a) == 0) return static_cast<int>(a.fd);
  IonAllocDataLegacy l{static_cast<size_t>(size), 4096, g_ion_heap_mask, g_ion_flags, 0};
  if (ioctl(g_ion, ION_IOC_ALLOC_LEGACY, &l) != 0) {
    LOGE("ION alloc %llu: %s", (unsigned long long)size, strerror(errno));
    return -1;
  }
  IonFdData share{l.handle, -1};
  int r = ioctl(g_ion, ION_IOC_SHARE_LEGACY, &share);
  IonHandleData h{l.handle};
  ioctl(g_ion, ION_IOC_FREE_LEGACY, &h);  // the dma-buf keeps the memory
  if (r != 0) {
    LOGE("ION share: %s", strerror(errno));
    return -1;
  }
  fcntl(share.fd, F_SETFD, FD_CLOEXEC);
  return share.fd;
}

// A screen buffer of the phone's own allocator, from the app; or -1.
int ScreenAlloc(const nscreen_request& r) {
  int s = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
  if (s < 0) return -1;
  struct sockaddr_un addr = {};
  addr.sun_family = AF_UNIX;
  memcpy(addr.sun_path + 1, NSCREEN_SOCKET, strlen(NSCREEN_SOCKET));  // abstract
  socklen_t len = offsetof(struct sockaddr_un, sun_path) + 1 + strlen(NSCREEN_SOCKET);
  struct timeval tv = {2, 0};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  int fd = -1;
  uint32_t reply = 0;
  struct iovec iov = {&reply, sizeof(reply)};
  alignas(struct cmsghdr) char control[CMSG_SPACE(sizeof(int))];
  struct msghdr m = {};
  m.msg_iov = &iov;
  m.msg_iovlen = 1;
  m.msg_control = control;
  m.msg_controllen = sizeof(control);
  if (connect(s, reinterpret_cast<struct sockaddr*>(&addr), len) == 0 &&
      send(s, &r, sizeof(r), MSG_NOSIGNAL) == static_cast<ssize_t>(sizeof(r)) &&
      recvmsg(s, &m, MSG_CMSG_CLOEXEC) == static_cast<ssize_t>(sizeof(reply))) {
    struct cmsghdr* c = CMSG_FIRSTHDR(&m);
    if (reply == NSCREEN_MAGIC && c && c->cmsg_type == SCM_RIGHTS) memcpy(&fd, CMSG_DATA(c), sizeof(fd));
  }
  close(s);
  __android_log_print(ANDROID_LOG_INFO, "nalloc", "screen buffer %ux%llu: %s", r.width,
                      (unsigned long long)(r.bytes / (r.stride * 4)), fd >= 0 ? "the phone's" : "our own");
  return fd;
}

bool Allocate(const BufferDescriptorInfo& d, const nmem::Layout& l, NativeHandle* out) {
  uint64_t usage = static_cast<uint64_t>(d.usage);
  uint64_t reserved = d.reservedSize > 0 ? static_cast<uint64_t>(d.reservedSize) : 0;
  char name[129] = {};
  memcpy(name, d.name.data(), 128);
  uint64_t total = l.size + NMEM_META_SIZE + reserved;
  uint64_t id = (static_cast<uint64_t>(getpid()) << 40) | g_next_id++;
  int fd = -1;
  if ((usage & (1u << 12)) /* COMPOSER_CLIENT_TARGET */ && l.format == nmem::RGBA_8888 &&
      d.layerCount <= 1)
    fd = ScreenAlloc({NSCREEN_MAGIC, static_cast<uint32_t>(d.width), 1, l.stride, total, id});
  if (fd < 0) fd = IonAlloc(total);
  if (fd < 0) {
    fd = memfd_create(name[0] ? name : "nmem", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) {
      LOGE("memfd_create: %s", strerror(errno));
      return false;
    }
    if (ftruncate(fd, total) != 0) {
      LOGE("ftruncate %llu: %s", (unsigned long long)l.size, strerror(errno));
      close(fd);
      return false;
    }
  }
  nmem_meta meta{};
  meta.magic = NMEM_MAGIC;
  meta.dataspace = 0;  // UNKNOWN
  meta.blend_mode = 0;  // INVALID
  meta.crop[2] = d.width;
  meta.crop[3] = d.height;
  for (auto& n : meta.dyn_len) n = ~0u;
  memcpy(meta.name, name, sizeof(meta.name) - 1);
  // Through a mapping: a dma-buf takes no pwrite(). The metadata page starts
  // at l.size, which needn't be page-aligned.
  uint64_t map_off = l.size & ~4095ull;
  uint64_t map_len = l.size - map_off + NMEM_META_SIZE;
  void* p = mmap(nullptr, map_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
                 static_cast<off_t>(map_off));
  if (p == MAP_FAILED) {
    LOGE("mmap for metadata: %s", strerror(errno));
    close(fd);
    return false;
  }
  memcpy(static_cast<uint8_t*>(p) + (l.size - map_off), &meta, sizeof(meta));
  munmap(p, map_len);
  nmem_ints h{};
  h.magic = NMEM_MAGIC;
  h.width = d.width;
  h.height = d.height;
  h.layers = d.layerCount ? d.layerCount : 1;
  h.format = static_cast<int32_t>(d.format);
  h.real_format = l.format;
  h.stride = l.stride;
  h.bpp = l.bpp;
  h.usage_lo = (uint32_t)usage;
  h.usage_hi = (uint32_t)(usage >> 32);
  h.size_lo = (uint32_t)l.size;
  h.size_hi = (uint32_t)(l.size >> 32);
  h.reserved_lo = (uint32_t)reserved;
  h.reserved_hi = (uint32_t)(reserved >> 32);
  h.id_lo = (uint32_t)id;
  h.id_hi = (uint32_t)(id >> 32);
  h.fourcc = l.fourcc;
  h.pid = getpid();
  out->fds.clear();
  out->fds.emplace_back(fd);
  out->ints.resize(NMEM_NUM_INTS);
  memcpy(out->ints.data(), &h, sizeof(h));
  return true;
}

class Allocator : public BnAllocator {
 public:
  ndk::ScopedAStatus allocate(const std::vector<uint8_t>&, int32_t, AllocationResult*) override {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
  }

  ndk::ScopedAStatus allocate2(const BufferDescriptorInfo& d, int32_t count,
                               AllocationResult* result) override {
    nmem::Layout l;
    if (count < 1 || count > 64 || d.reservedSize < 0 || d.reservedSize > (1 << 24))
      return Error(AllocationError::BAD_DESCRIPTOR);
    if (!nmem::layout(static_cast<int32_t>(d.format), static_cast<uint64_t>(d.usage), d.width,
                      d.height, d.layerCount, &l))
      return Error(AllocationError::UNSUPPORTED);
    result->stride = l.stride;
    result->buffers.resize(count);
    for (int i = 0; i < count; i++) {
      if (!Allocate(d, l, &result->buffers[i])) {
        result->buffers.clear();
        return Error(AllocationError::NO_RESOURCES);
      }
    }
    return ndk::ScopedAStatus::ok();
  }

  ndk::ScopedAStatus isSupported(const BufferDescriptorInfo& d, bool* out) override {
    nmem::Layout l;
    *out = nmem::layout(static_cast<int32_t>(d.format), static_cast<uint64_t>(d.usage), d.width,
                        d.height, d.layerCount, &l);
    // Not 24-bit colour for drawing. If it is, libvulkan also asks the driver,
    // through a Vulkan 1.1 function it doesn't check for: Mesa doesn't have it
    // for an app that asked for Vulkan 1.0, and the app crashed (Payback 3).
    // Such a buffer can still be had.
    if (static_cast<int32_t>(d.format) == nmem::RGB_888 &&
        (static_cast<uint64_t>(d.usage) & (1 << 9 /* GPU_RENDER_TARGET */)))
      *out = false;
    return ndk::ScopedAStatus::ok();
  }

  ndk::ScopedAStatus getIMapperLibrarySuffix(std::string* out) override {
    *out = "native";
    return ndk::ScopedAStatus::ok();
  }
};

}  // namespace

int main() {
  ABinderProcess_setThreadPoolMaxThreadCount(4);
  ABinderProcess_startThreadPool();
  auto service = ndk::SharedRefBase::make<Allocator>();
  std::string name = std::string(Allocator::descriptor) + "/default";
  binder_status_t st = AServiceManager_addService(service->asBinder().get(), name.c_str());
  if (st != STATUS_OK) {
    LOGE("addService %s: %d", name.c_str(), st);
    return 1;
  }
  ABinderProcess_joinThreadPool();
  return 1;
}
