/*
 * nvideo's protocol: Android 17's side (c2phone.cpp, in the root) has a video
 * decoded by the phone's own decoder (nvideo.cpp, in the app). One connection
 * to NVIDEO_SOCKET (under the root) per decoder; messages of one size, some
 * with bytes after them, one with a file descriptor.
 *
 *   NV_OPEN    ->  size, codec name (bytes)         <-  NV_OPENED  status
 *   NV_INPUT   ->  ts, flags, one frame (bytes)
 *                                                   <-  NV_OUTPUT  a picture is ready: id, ts, its size
 *   NV_RENDER  ->  id, where it goes (fd, layout)   <-  NV_DONE    written there (or not: status)
 *   NV_FLUSH   ->  gen: forget everything sent      <-  (outputs carry the gen they belong to)
 *                                                   <-  NV_ERROR   the decoder gave up
 */
#pragma once

#include <stdint.h>

#define NVIDEO_SOCKET "/dev/socket/nvideo"
#define NVIDEO_MAGIC 0x6469766e  // 'nvid'
#define NVIDEO_MAX_INPUT (16u << 20)
#define NVIDEO_MAX_NAME 256u

enum { NV_OPEN = 1, NV_OPENED, NV_INPUT, NV_OUTPUT, NV_RENDER, NV_DONE, NV_FLUSH, NV_ERROR };
enum { NV_FLAG_EOS = 1, NV_FLAG_CONFIG = 2, NV_FLAG_DISCARD = 4 };

struct nv_open { int32_t width, height, max_width, max_height, fps, max_input; };
struct nv_output {
  int32_t width, height;
  int32_t range, standard, transfer;  // MediaFormat's numbers; 0: not said
  int32_t decode_us;                  // since its input was sent
};
// 8-bit 4:2:0, each plane on its own (YV12)
struct nv_render {
  uint64_t buffer;  // the buffer's name, for keeping its mapping
  uint64_t map_size;
  uint32_t y, cb, cr;  // offsets
  uint32_t y_stride, c_stride;
  uint32_t width, height;
};
struct nv_done { int32_t copy_us; };

struct nv_msg {
  uint32_t magic;
  uint32_t type;
  uint32_t size;   // bytes after this message
  uint32_t flags;
  int64_t ts;
  uint32_t id;
  uint32_t gen;
  int32_t status;
  uint32_t pad;
  union {
    struct nv_open open;
    struct nv_output output;
    struct nv_render render;
    struct nv_done done;
    uint8_t space[56];
  };
};

#ifdef __cplusplus
static_assert(sizeof(struct nv_msg) == 96, "nv_msg");
#endif
