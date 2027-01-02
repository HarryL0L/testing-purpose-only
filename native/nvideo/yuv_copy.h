/* Planes of a decoded picture, from the decoder's layout to separate planes. */
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

static inline void nv_copy(uint8_t* to, size_t to_stride, const uint8_t* from, ptrdiff_t from_stride,
                           int step, uint32_t w, uint32_t h) {
  if (step == 1 && from_stride == static_cast<ptrdiff_t>(to_stride)) {  // all at once
    memcpy(to, from, to_stride * (h - 1) + w);
    return;
  }
  for (uint32_t y = 0; y < h; y++, to += to_stride, from += from_stride) {
    if (step == 1)
      memcpy(to, from, w);
    else
      for (uint32_t x = 0; x < w; x++) to[x] = from[x * static_cast<uint32_t>(step)];
  }
}

// Both chroma planes; interleaved ones (NV12, NV21) in one go.
static inline void nv_copy2(uint8_t* cb, uint8_t* cr, size_t to_stride, const uint8_t* from_cb,
                            const uint8_t* from_cr, ptrdiff_t cb_stride, ptrdiff_t cr_stride, int cb_step,
                            int cr_step, uint32_t w, uint32_t h) {
  bool nv12 = from_cr == from_cb + 1, nv21 = from_cb == from_cr + 1;
  if (cb_step != 2 || cr_step != 2 || cb_stride != cr_stride || (!nv12 && !nv21)) {
    nv_copy(cb, to_stride, from_cb, cb_stride, cb_step, w, h);
    nv_copy(cr, to_stride, from_cr, cr_stride, cr_step, w, h);
    return;
  }
  const uint8_t* from = nv12 ? from_cb : from_cr;
  uint8_t* first = nv12 ? cb : cr;
  uint8_t* second = nv12 ? cr : cb;
  for (uint32_t y = 0; y < h; y++, from += cb_stride, first += to_stride, second += to_stride) {
    uint32_t x = 0;
#ifdef __ARM_NEON
    for (; x + 16 <= w; x += 16) {
      uint8x16x2_t v = vld2q_u8(from + 2 * x);
      vst1q_u8(first + x, v.val[0]);
      vst1q_u8(second + x, v.val[1]);
    }
#endif
    for (; x < w; x++) {
      first[x] = from[2 * x];
      second[x] = from[2 * x + 1];
    }
  }
}
