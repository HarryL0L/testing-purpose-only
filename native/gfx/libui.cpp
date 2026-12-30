/*
 * libui.so for the Vulkan driver APEX (com.google.cf.vulkan). PanVK asks the
 * framework's libui for the layout of a buffer (u_gralloc_libui.c), but the
 * driver's linker namespace has no libui, and it refuses buffers without CPU
 * usage when nobody tells their layout: SurfaceFlinger then aborts on its
 * first frame ("Failed to create a valid texture"). This one is found next to
 * the driver and has just the calls Mesa looks up, answered from the handle
 * (nmem.h): native mode's buffers are always linear.
 */
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "nmem.h"
#include "nmem_format.h"

struct native_handle_t {
  int version, numFds, numInts;
  int data[0];
};

// aidl::android::hardware::graphics::common::PlaneLayout and the libc++
// vector it comes in, as Mesa reads them. Mesa frees the array with free().
struct Vector {
  void *begin, *end, *cap;
};
struct PlaneLayout {
  Vector components;
  int64_t offset, increment_bits, stride, width, height, size, hsub, vsub;
};
static_assert(sizeof(PlaneLayout) == 88, "PlaneLayout");
static_assert(offsetof(PlaneLayout, stride) == 40, "PlaneLayout");

static bool describe(const native_handle_t* h, nmem::Layout* l) {
  if (!h || h->numFds < 1 || h->numInts < (int)NMEM_NUM_INTS) return false;
  const nmem_ints* n = reinterpret_cast<const nmem_ints*>(&h->data[h->numFds]);
  return n->magic == NMEM_MAGIC &&
         nmem::layout(n->format, nmem_u64(n->usage_lo, n->usage_hi), n->width, n->height,
                      n->layers, l) &&
         l->fourcc;
}

#define API extern "C" __attribute__((visibility("default")))

// android::Singleton<android::GraphicBufferMapper>::getInstance()
API void* _ZN7android9SingletonINS_19GraphicBufferMapperEE11getInstanceEv() {
  static uint64_t mapper;
  return &mapper;
}

// status_t android::GraphicBufferMapper::getPixelFormatFourCC(buffer_handle_t, uint32_t*)
API int32_t _ZN7android19GraphicBufferMapper20getPixelFormatFourCCEPK13native_handlePj(
    void*, const native_handle_t* h, uint32_t* out) {
  nmem::Layout l;
  if (!describe(h, &l)) return -EINVAL;
  *out = l.fourcc;
  return 0;
}

// status_t android::GraphicBufferMapper::getPixelFormatModifier(buffer_handle_t, uint64_t*)
API int32_t _ZN7android19GraphicBufferMapper22getPixelFormatModifierEPK13native_handlePm(
    void*, const native_handle_t* h, uint64_t* out) {
  nmem::Layout l;
  if (!describe(h, &l)) return -EINVAL;
  *out = 0;  // DRM_FORMAT_MOD_LINEAR
  return 0;
}

// status_t android::GraphicBufferMapper::getPlaneLayouts(buffer_handle_t,
//                                                        std::vector<PlaneLayout>*)
API int32_t
_ZN7android19GraphicBufferMapper15getPlaneLayoutsEPK13native_handlePNSt3__16vectorIN4aidl7android8hardware8graphics6common11PlaneLayoutENS4_9allocatorISB_EEEE(
    void*, const native_handle_t* h, Vector* out) {
  nmem::Layout l;
  if (!describe(h, &l)) return -EINVAL;
  PlaneLayout* p = static_cast<PlaneLayout*>(calloc(l.nplanes, sizeof(PlaneLayout)));
  if (!p) return -ENOMEM;
  for (int i = 0; i < l.nplanes; i++) {
    const nmem::Plane& s = l.plane[i];
    p[i] = {{},
            (int64_t)s.offset,
            (int64_t)s.increment_bits,
            (int64_t)s.stride_bytes,
            (int64_t)s.width,
            (int64_t)s.height,
            (int64_t)s.size,
            (int64_t)s.hsub,
            (int64_t)s.vsub};
  }
  out->begin = p;
  out->end = out->cap = p + l.nplanes;
  return 0;
}
