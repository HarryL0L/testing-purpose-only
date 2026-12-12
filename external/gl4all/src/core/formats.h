/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Desktop internal format -> ES storage format mapping. */
#pragma once

#include "gl4a_internal.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Desktop-only enums missing from glcorearb.h */
#define GL4A_COMPRESSED_RGB_S3TC_DXT1 0x83F0
#define GL4A_COMPRESSED_RGBA_S3TC_DXT1 0x83F1
#define GL4A_COMPRESSED_RGBA_S3TC_DXT3 0x83F2
#define GL4A_COMPRESSED_RGBA_S3TC_DXT5 0x83F3
#define GL4A_COMPRESSED_SRGB_S3TC_DXT1 0x8C4C
#define GL4A_COMPRESSED_SRGB_ALPHA_S3TC_DXT1 0x8C4D
#define GL4A_COMPRESSED_SRGB_ALPHA_S3TC_DXT3 0x8C4E
#define GL4A_COMPRESSED_SRGB_ALPHA_S3TC_DXT5 0x8C4F
#define GL4A_R16_EXT 0x822A
#define GL4A_RG16_EXT 0x822C
#define GL4A_RGBA16_EXT 0x805B
#define GL4A_R16_SNORM_EXT 0x8F98
#define GL4A_RG16_SNORM_EXT 0x8F99
#define GL4A_RGBA16_SNORM_EXT 0x8F9B

enum gl4a_fmt_flags {
    GL4A_FMT_COMPRESSED = 1 << 0, /* desktop format is compressed */
    GL4A_FMT_CPU_DECODE = 1 << 1, /* compressed data decoded on the CPU */
    GL4A_FMT_DEPTH = 1 << 2,
    GL4A_FMT_STENCIL = 1 << 3,
    GL4A_FMT_INTEGER = 1 << 4,
    GL4A_FMT_SRGB = 1 << 5,
    GL4A_FMT_NATIVE_COMPRESSED = 1 << 6, /* passed to the driver as compressed data */
    GL4A_FMT_EXPANDED = 1 << 7,  /* storage has more components than the desktop format */
};

struct gl4a_format_info {
    GLenum gl;          /* desktop internal format */
    GLenum es;          /* ES internal format used for storage */
    GLenum format;      /* canonical ES upload format */
    GLenum type;        /* canonical ES upload type */
    GLenum base;        /* desktop base internal format (for queries) */
    unsigned flags;
    uint8_t block_w, block_h, block_bytes; /* compressed formats */
};

/* Channel size (and GL_TEXTURE_*_TYPE) of a format GL4ALL stores in a float format of
 * more precision; channel 0..3 = R, G, B, A. -1 if the storage reports it right. */
int gl4a_format_app_bits(const struct gl4a_format_info *f, int channel, GLenum *type);

/* Looks up a sized/compressed desktop internal format (NULL if unknown). */
const struct gl4a_format_info *gl4a_format_lookup(GLenum internalformat);
/* Resolves unsized internal formats (GL_RGBA, GL_DEPTH_COMPONENT, ...) using the
 * client format/type, then looks up the result. */
const struct gl4a_format_info *gl4a_format_resolve(GLenum internalformat, GLenum format,
                                                   GLenum type);
/* True if ES accepts (format,type) for uploads into fmt->es storage directly. */
bool gl4a_format_es_accepts(const struct gl4a_format_info *fmt, GLenum format, GLenum type);
/* Decodes CPU-decoded compressed formats into canonical fmt->format/type pixels. */
bool gl4a_decompress(const struct gl4a_format_info *fmt, const void *src, size_t src_size,
                     int w, int h, int d, void *dst);
size_t gl4a_compressed_size(const struct gl4a_format_info *fmt, int w, int h, int d);

#ifdef __cplusplus
}
#endif
