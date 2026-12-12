/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Format mapping table and CPU decoders for compressed formats ES lacks. */
#include "formats.h"
#include "pixels.h"
#include "bptc.h"

#include <string.h>

#define F_C GL4A_FMT_COMPRESSED
#define F_CPU (GL4A_FMT_COMPRESSED | GL4A_FMT_CPU_DECODE)
#define F_NC (GL4A_FMT_COMPRESSED | GL4A_FMT_NATIVE_COMPRESSED)
#define F_D GL4A_FMT_DEPTH
#define F_S GL4A_FMT_STENCIL
#define F_I GL4A_FMT_INTEGER
#define F_SRGB GL4A_FMT_SRGB
#define F_X GL4A_FMT_EXPANDED

static const struct gl4a_format_info formats[] = {
    /* unsigned normalized */
    { GL_R8, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_RED, 0 },
    { GL_RG8, GL_RG8, GL_RG, GL_UNSIGNED_BYTE, GL_RG, 0 },
    { GL_RGB8, GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE, GL_RGB, 0 },
    { GL_RGBA8, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA, 0 },
    { GL_R3_G3_B2, GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE, GL_RGB, 0 },
    { GL_RGB4, GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE, GL_RGB, 0 },
    { GL_RGB5, GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE, GL_RGB, 0 },
    { GL_RGB565, GL_RGB565, GL_RGB, GL_UNSIGNED_BYTE, GL_RGB, 0 },
    { GL_RGB10, GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, GL_RGB, F_X },
    { GL_RGB12, GL_RGBA32F, GL_RGBA, GL_FLOAT, GL_RGB, F_X }, /* half floats lose bits */
    { GL_RGBA2, GL_RGBA4, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA, 0 },
    { GL_RGBA4, GL_RGBA4, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA, 0 },
    { GL_RGB5_A1, GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA, 0 },
    { GL_RGB10_A2, GL_RGB10_A2, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, GL_RGBA, 0 },
    { GL_RGBA12, GL_RGBA32F, GL_RGBA, GL_FLOAT, GL_RGBA, 0 },
    { GL_SRGB8, GL_SRGB8, GL_RGB, GL_UNSIGNED_BYTE, GL_RGB, F_SRGB },
    { GL_SRGB8_ALPHA8, GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA, F_SRGB },
    /* 16-bit normalized: lossless float fallback when EXT_texture_norm16 is missing */
    { GL_R16, GL_R32F, GL_RED, GL_FLOAT, GL_RED, 0 },
    { GL_RG16, GL_RG32F, GL_RG, GL_FLOAT, GL_RG, 0 },
    { GL_RGB16, GL_RGBA32F, GL_RGBA, GL_FLOAT, GL_RGB, F_X },
    { GL_RGBA16, GL_RGBA32F, GL_RGBA, GL_FLOAT, GL_RGBA, 0 },
    { GL_R16_SNORM, GL_R32F, GL_RED, GL_FLOAT, GL_RED, 0 },
    { GL_RG16_SNORM, GL_RG32F, GL_RG, GL_FLOAT, GL_RG, 0 },
    { GL_RGB16_SNORM, GL_RGBA32F, GL_RGBA, GL_FLOAT, GL_RGB, F_X },
    { GL_RGBA16_SNORM, GL_RGBA32F, GL_RGBA, GL_FLOAT, GL_RGBA, 0 },
    /* signed normalized */
    { GL_R8_SNORM, GL_R8_SNORM, GL_RED, GL_BYTE, GL_RED, 0 },
    { GL_RG8_SNORM, GL_RG8_SNORM, GL_RG, GL_BYTE, GL_RG, 0 },
    { GL_RGB8_SNORM, GL_RGB8_SNORM, GL_RGB, GL_BYTE, GL_RGB, 0 },
    { GL_RGBA8_SNORM, GL_RGBA8_SNORM, GL_RGBA, GL_BYTE, GL_RGBA, 0 },
    /* float (RGB16F/RGB32F are stored as RGBA so they stay color-renderable) */
    { GL_R16F, GL_R16F, GL_RED, GL_HALF_FLOAT, GL_RED, 0 },
    { GL_RG16F, GL_RG16F, GL_RG, GL_HALF_FLOAT, GL_RG, 0 },
    { GL_RGB16F, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, GL_RGB, F_X },
    { GL_RGBA16F, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, GL_RGBA, 0 },
    { GL_R32F, GL_R32F, GL_RED, GL_FLOAT, GL_RED, 0 },
    { GL_RG32F, GL_RG32F, GL_RG, GL_FLOAT, GL_RG, 0 },
    { GL_RGB32F, GL_RGBA32F, GL_RGBA, GL_FLOAT, GL_RGB, F_X },
    { GL_RGBA32F, GL_RGBA32F, GL_RGBA, GL_FLOAT, GL_RGBA, 0 },
    { GL_R11F_G11F_B10F, GL_R11F_G11F_B10F, GL_RGB, GL_FLOAT, GL_RGB, 0 },
    /* compatibility-profile alpha/luminance/intensity: one or two channels and a swizzle
     * (texture.c), 8 bits each */
    { GL_ALPHA4, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_ALPHA, 0 },
    { GL_ALPHA8, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_ALPHA, 0 },
    { GL_ALPHA12, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_ALPHA, 0 },
    { GL_ALPHA16, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_ALPHA, 0 },
    { GL_LUMINANCE4, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_LUMINANCE, 0 },
    { GL_LUMINANCE8, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_LUMINANCE, 0 },
    { GL_LUMINANCE12, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_LUMINANCE, 0 },
    { GL_LUMINANCE16, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_LUMINANCE, 0 },
    { GL_LUMINANCE4_ALPHA4, GL_RG8, GL_RG, GL_UNSIGNED_BYTE, GL_LUMINANCE_ALPHA, 0 },
    { GL_LUMINANCE6_ALPHA2, GL_RG8, GL_RG, GL_UNSIGNED_BYTE, GL_LUMINANCE_ALPHA, 0 },
    { GL_LUMINANCE8_ALPHA8, GL_RG8, GL_RG, GL_UNSIGNED_BYTE, GL_LUMINANCE_ALPHA, 0 },
    { GL_LUMINANCE12_ALPHA4, GL_RG8, GL_RG, GL_UNSIGNED_BYTE, GL_LUMINANCE_ALPHA, 0 },
    { GL_LUMINANCE12_ALPHA12, GL_RG8, GL_RG, GL_UNSIGNED_BYTE, GL_LUMINANCE_ALPHA, 0 },
    { GL_LUMINANCE16_ALPHA16, GL_RG8, GL_RG, GL_UNSIGNED_BYTE, GL_LUMINANCE_ALPHA, 0 },
    { GL_INTENSITY4, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_INTENSITY, 0 },
    { GL_INTENSITY8, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_INTENSITY, 0 },
    { GL_INTENSITY12, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_INTENSITY, 0 },
    { GL_INTENSITY16, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_INTENSITY, 0 },
    { GL_RGB9_E5, GL_RGB9_E5, GL_RGB, GL_FLOAT, GL_RGB, 0 },
    /* integer */
    { GL_R8I, GL_R8I, GL_RED_INTEGER, GL_BYTE, GL_RED, F_I },
    { GL_R8UI, GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE, GL_RED, F_I },
    { GL_R16I, GL_R16I, GL_RED_INTEGER, GL_SHORT, GL_RED, F_I },
    { GL_R16UI, GL_R16UI, GL_RED_INTEGER, GL_UNSIGNED_SHORT, GL_RED, F_I },
    { GL_R32I, GL_R32I, GL_RED_INTEGER, GL_INT, GL_RED, F_I },
    { GL_R32UI, GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, GL_RED, F_I },
    { GL_RG8I, GL_RG8I, GL_RG_INTEGER, GL_BYTE, GL_RG, F_I },
    { GL_RG8UI, GL_RG8UI, GL_RG_INTEGER, GL_UNSIGNED_BYTE, GL_RG, F_I },
    { GL_RG16I, GL_RG16I, GL_RG_INTEGER, GL_SHORT, GL_RG, F_I },
    { GL_RG16UI, GL_RG16UI, GL_RG_INTEGER, GL_UNSIGNED_SHORT, GL_RG, F_I },
    { GL_RG32I, GL_RG32I, GL_RG_INTEGER, GL_INT, GL_RG, F_I },
    { GL_RG32UI, GL_RG32UI, GL_RG_INTEGER, GL_UNSIGNED_INT, GL_RG, F_I },
    { GL_RGB8I, GL_RGB8I, GL_RGB_INTEGER, GL_BYTE, GL_RGB, F_I },
    { GL_RGB8UI, GL_RGB8UI, GL_RGB_INTEGER, GL_UNSIGNED_BYTE, GL_RGB, F_I },
    { GL_RGB16I, GL_RGB16I, GL_RGB_INTEGER, GL_SHORT, GL_RGB, F_I },
    { GL_RGB16UI, GL_RGB16UI, GL_RGB_INTEGER, GL_UNSIGNED_SHORT, GL_RGB, F_I },
    { GL_RGB32I, GL_RGB32I, GL_RGB_INTEGER, GL_INT, GL_RGB, F_I },
    { GL_RGB32UI, GL_RGB32UI, GL_RGB_INTEGER, GL_UNSIGNED_INT, GL_RGB, F_I },
    { GL_RGBA8I, GL_RGBA8I, GL_RGBA_INTEGER, GL_BYTE, GL_RGBA, F_I },
    { GL_RGBA8UI, GL_RGBA8UI, GL_RGBA_INTEGER, GL_UNSIGNED_BYTE, GL_RGBA, F_I },
    { GL_RGBA16I, GL_RGBA16I, GL_RGBA_INTEGER, GL_SHORT, GL_RGBA, F_I },
    { GL_RGBA16UI, GL_RGBA16UI, GL_RGBA_INTEGER, GL_UNSIGNED_SHORT, GL_RGBA, F_I },
    { GL_RGBA32I, GL_RGBA32I, GL_RGBA_INTEGER, GL_INT, GL_RGBA, F_I },
    { GL_RGBA32UI, GL_RGBA32UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT, GL_RGBA, F_I },
    { GL_RGB10_A2UI, GL_RGB10_A2UI, GL_RGBA_INTEGER, GL_UNSIGNED_INT_2_10_10_10_REV, GL_RGBA, F_I },
    /* depth / stencil */
    { GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT16, GL_DEPTH_COMPONENT, GL_UNSIGNED_SHORT,
      GL_DEPTH_COMPONENT, F_D },
    { GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT,
      GL_DEPTH_COMPONENT, F_D },
    { GL_DEPTH_COMPONENT32, GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT,
      GL_DEPTH_COMPONENT, F_D },
    { GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT32F, GL_DEPTH_COMPONENT, GL_FLOAT,
      GL_DEPTH_COMPONENT, F_D },
    { GL_DEPTH24_STENCIL8, GL_DEPTH24_STENCIL8, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8,
      GL_DEPTH_STENCIL, F_D | F_S },
    { GL_DEPTH32F_STENCIL8, GL_DEPTH32F_STENCIL8, GL_DEPTH_STENCIL,
      GL_FLOAT_32_UNSIGNED_INT_24_8_REV, GL_DEPTH_STENCIL, F_D | F_S },
    { GL_STENCIL_INDEX8, GL_STENCIL_INDEX8, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE,
      GL_STENCIL_INDEX, F_S },
    /* generic compressed formats: stored uncompressed */
    { GL_COMPRESSED_RED, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_RED, 0 },
    { GL_COMPRESSED_RG, GL_RG8, GL_RG, GL_UNSIGNED_BYTE, GL_RG, 0 },
    { GL_COMPRESSED_RGB, GL_RGB8, GL_RGB, GL_UNSIGNED_BYTE, GL_RGB, 0 },
    { GL_COMPRESSED_RGBA, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA, 0 },
    { GL_COMPRESSED_SRGB, GL_SRGB8, GL_RGB, GL_UNSIGNED_BYTE, GL_RGB, F_SRGB },
    { GL_COMPRESSED_SRGB_ALPHA, GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA, F_SRGB },
    /* S3TC / RGTC: decoded on the CPU */
    { GL4A_COMPRESSED_RGB_S3TC_DXT1, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGB, F_CPU, 4, 4, 8 },
    { GL4A_COMPRESSED_RGBA_S3TC_DXT1, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA, F_CPU, 4, 4, 8 },
    { GL4A_COMPRESSED_RGBA_S3TC_DXT3, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA, F_CPU, 4, 4, 16 },
    { GL4A_COMPRESSED_RGBA_S3TC_DXT5, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA, F_CPU, 4, 4, 16 },
    { GL4A_COMPRESSED_SRGB_S3TC_DXT1, GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGB,
      F_CPU | F_SRGB, 4, 4, 8 },
    { GL4A_COMPRESSED_SRGB_ALPHA_S3TC_DXT1, GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA,
      F_CPU | F_SRGB, 4, 4, 8 },
    { GL4A_COMPRESSED_SRGB_ALPHA_S3TC_DXT3, GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA,
      F_CPU | F_SRGB, 4, 4, 16 },
    { GL4A_COMPRESSED_SRGB_ALPHA_S3TC_DXT5, GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA,
      F_CPU | F_SRGB, 4, 4, 16 },
    { GL_COMPRESSED_RED_RGTC1, GL_R8, GL_RED, GL_UNSIGNED_BYTE, GL_RED, F_CPU, 4, 4, 8 },
    { GL_COMPRESSED_SIGNED_RED_RGTC1, GL_R8_SNORM, GL_RED, GL_BYTE, GL_RED, F_CPU, 4, 4, 8 },
    { GL_COMPRESSED_RG_RGTC2, GL_RG8, GL_RG, GL_UNSIGNED_BYTE, GL_RG, F_CPU, 4, 4, 16 },
    { GL_COMPRESSED_SIGNED_RG_RGTC2, GL_RG8_SNORM, GL_RG, GL_BYTE, GL_RG, F_CPU, 4, 4, 16 },
    /* BPTC: decoded on the CPU */
    { GL_COMPRESSED_RGBA_BPTC_UNORM, GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA, F_CPU, 4, 4, 16 },
    { GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM, GL_SRGB8_ALPHA8, GL_RGBA, GL_UNSIGNED_BYTE, GL_RGBA,
      F_CPU | F_SRGB, 4, 4, 16 },
    { GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, GL_RGB, F_CPU, 4, 4, 16 },
    { GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, GL_RGB, F_CPU, 4, 4, 16 },
    /* ETC2 / EAC: native in ES 3.0 */
    { GL_COMPRESSED_RGB8_ETC2, GL_COMPRESSED_RGB8_ETC2, 0, 0, GL_RGB, F_NC, 4, 4, 8 },
    { GL_COMPRESSED_SRGB8_ETC2, GL_COMPRESSED_SRGB8_ETC2, 0, 0, GL_RGB, F_NC | F_SRGB, 4, 4, 8 },
    { GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2, GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2,
      0, 0, GL_RGBA, F_NC, 4, 4, 8 },
    { GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2, GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2,
      0, 0, GL_RGBA, F_NC | F_SRGB, 4, 4, 8 },
    { GL_COMPRESSED_RGBA8_ETC2_EAC, GL_COMPRESSED_RGBA8_ETC2_EAC, 0, 0, GL_RGBA, F_NC, 4, 4, 16 },
    { GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC, GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC, 0, 0, GL_RGBA,
      F_NC | F_SRGB, 4, 4, 16 },
    { GL_COMPRESSED_R11_EAC, GL_COMPRESSED_R11_EAC, 0, 0, GL_RED, F_NC, 4, 4, 8 },
    { GL_COMPRESSED_SIGNED_R11_EAC, GL_COMPRESSED_SIGNED_R11_EAC, 0, 0, GL_RED, F_NC, 4, 4, 8 },
    { GL_COMPRESSED_RG11_EAC, GL_COMPRESSED_RG11_EAC, 0, 0, GL_RG, F_NC, 4, 4, 16 },
    { GL_COMPRESSED_SIGNED_RG11_EAC, GL_COMPRESSED_SIGNED_RG11_EAC, 0, 0, GL_RG, F_NC, 4, 4, 16 },
};

static const struct gl4a_format_info norm16_formats[] = {
    { GL_R16, GL4A_R16_EXT, GL_RED, GL_UNSIGNED_SHORT, GL_RED, 0 },
    { GL_RG16, GL4A_RG16_EXT, GL_RG, GL_UNSIGNED_SHORT, GL_RG, 0 },
    { GL_RGBA16, GL4A_RGBA16_EXT, GL_RGBA, GL_UNSIGNED_SHORT, GL_RGBA, 0 },
    { GL_R16_SNORM, GL4A_R16_SNORM_EXT, GL_RED, GL_SHORT, GL_RED, 0 },
    { GL_RG16_SNORM, GL4A_RG16_SNORM_EXT, GL_RG, GL_SHORT, GL_RG, 0 },
    { GL_RGBA16_SNORM, GL4A_RGBA16_SNORM_EXT, GL_RGBA, GL_SHORT, GL_RGBA, 0 },
};

/* ASTC LDR (2D blocks of 16 bytes): native when the driver has
 * GL_KHR_texture_compression_astc_ldr, not decoded otherwise. */
#define ASTC(rgba, srgb, w, h) \
    { rgba, rgba, 0, 0, GL_RGBA, F_NC, w, h, 16 }, { srgb, srgb, 0, 0, GL_RGBA, F_NC | F_SRGB, w, h, 16 }
static const struct gl4a_format_info astc_formats[] = {
    ASTC(0x93B0, 0x93D0, 4, 4),
    ASTC(0x93B1, 0x93D1, 5, 4),
    ASTC(0x93B2, 0x93D2, 5, 5),
    ASTC(0x93B3, 0x93D3, 6, 5),
    ASTC(0x93B4, 0x93D4, 6, 6),
    ASTC(0x93B5, 0x93D5, 8, 5),
    ASTC(0x93B6, 0x93D6, 8, 6),
    ASTC(0x93B7, 0x93D7, 8, 8),
    ASTC(0x93B8, 0x93D8, 10, 5),
    ASTC(0x93B9, 0x93D9, 10, 6),
    ASTC(0x93BA, 0x93DA, 10, 8),
    ASTC(0x93BB, 0x93DB, 10, 10),
    ASTC(0x93BC, 0x93DC, 12, 10),
    ASTC(0x93BD, 0x93DD, 12, 12),
};
#undef ASTC

const struct gl4a_format_info *gl4a_format_lookup(GLenum ifmt)
{
    if (ifmt == GL_R16F && gl4a_caps.r16f_as_r32f) {
        static const struct gl4a_format_info r16f = { GL_R16F, GL_R32F, GL_RED, GL_FLOAT, GL_RED, 0 };
        return &r16f;
    }
    if (ifmt == GL_R16F && gl4a_caps.r16f_as_rgba16f) {
        static const struct gl4a_format_info r16f = { GL_R16F, GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT,
                                                      GL_RED, F_X };
        return &r16f;
    }
    if (gl4a_caps.texture_norm16)
        for (unsigned i = 0; i < GL4A_ARRAY_SIZE(norm16_formats); i++)
            if (norm16_formats[i].gl == ifmt)
                return &norm16_formats[i];
    if (gl4a_caps.astc_ldr && ifmt >= 0x93B0 && ifmt <= 0x93DD)
        for (unsigned i = 0; i < GL4A_ARRAY_SIZE(astc_formats); i++)
            if (astc_formats[i].gl == ifmt)
                return &astc_formats[i];
    for (unsigned i = 0; i < GL4A_ARRAY_SIZE(formats); i++)
        if (formats[i].gl == ifmt) {
            /* alpha / luminance / intensity exist only in the compatibility profile */
            GLenum b = formats[i].base;
            if ((b == GL_ALPHA || b == GL_LUMINANCE || b == GL_LUMINANCE_ALPHA ||
                 b == GL_INTENSITY) && !(gl4a_current && gl4a_current->compat))
                return NULL;
            /* Native S3TC/RGTC if the driver happens to support them. */
            if ((formats[i].flags & GL4A_FMT_CPU_DECODE) &&
                ((gl4a_caps.s3tc && ifmt >= 0x83F0 && ifmt <= 0x83F3) ||
                 (gl4a_caps.rgtc && ifmt >= GL_COMPRESSED_RED_RGTC1 &&
                  ifmt <= GL_COMPRESSED_SIGNED_RG_RGTC2) ||
                 (gl4a_caps.bptc && ifmt >= GL_COMPRESSED_RGBA_BPTC_UNORM &&
                  ifmt <= GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT))) {
                static __thread struct gl4a_format_info native;
                native = formats[i];
                native.es = ifmt;
                native.flags = F_NC | (formats[i].flags & F_SRGB);
                return &native;
            }
            return &formats[i];
        }
    return NULL;
}

const struct gl4a_format_info *gl4a_format_resolve(GLenum ifmt, GLenum format, GLenum type)
{
    GLenum sized = ifmt;
    bool f32 = type == GL_FLOAT, f16 = type == GL_HALF_FLOAT;
    bool u16 = type == GL_UNSIGNED_SHORT, s8 = type == GL_BYTE;
    bool compat = gl4a_current && gl4a_current->compat;
    switch (ifmt) {
    case GL_ALPHA: sized = GL_ALPHA8; break;
    case GL_LUMINANCE: sized = GL_LUMINANCE8; break;
    case GL_LUMINANCE_ALPHA: sized = GL_LUMINANCE8_ALPHA8; break;
    case GL_INTENSITY: sized = GL_INTENSITY8; break;
    case 1: case GL_RED:
        if (ifmt == 1 && compat) { /* legacy "1 component" is luminance */
            sized = GL_LUMINANCE8;
            break;
        }
        sized = f32 ? GL_R32F : f16 ? GL_R16F : u16 ? GL_R16 : s8 ? GL_R8_SNORM : GL_R8;
        break;
    case 2: case GL_RG:
        if (ifmt == 2 && compat) {
            sized = GL_LUMINANCE8_ALPHA8;
            break;
        }
        sized = f32 ? GL_RG32F : f16 ? GL_RG16F : u16 ? GL_RG16 : s8 ? GL_RG8_SNORM : GL_RG8;
        break;
    case 3: case GL_RGB:
        sized = f32 ? GL_RGB32F : f16 ? GL_RGB16F : u16 ? GL_RGB16 : s8 ? GL_RGB8_SNORM
                : type == GL_UNSIGNED_SHORT_5_6_5 ? GL_RGB565
                : type == GL_UNSIGNED_INT_10F_11F_11F_REV ? GL_R11F_G11F_B10F
                : type == GL_UNSIGNED_INT_5_9_9_9_REV ? GL_RGB9_E5 : GL_RGB8;
        break;
    case 4: case GL_RGBA:
        sized = f32 ? GL_RGBA32F : f16 ? GL_RGBA16F : u16 ? GL_RGBA16 : s8 ? GL_RGBA8_SNORM
                : type == GL_UNSIGNED_SHORT_4_4_4_4 ? GL_RGBA4
                : type == GL_UNSIGNED_SHORT_5_5_5_1 ? GL_RGB5_A1
                : type == GL_UNSIGNED_INT_2_10_10_10_REV ? GL_RGB10_A2 : GL_RGBA8;
        break;
    case GL_SRGB: sized = GL_SRGB8; break;
    case GL_SRGB_ALPHA: sized = GL_SRGB8_ALPHA8; break;
    case GL_DEPTH_COMPONENT:
        sized = f32 ? GL_DEPTH_COMPONENT32F : u16 ? GL_DEPTH_COMPONENT16 : GL_DEPTH_COMPONENT24;
        break;
    case GL_DEPTH_STENCIL:
        sized = type == GL_FLOAT_32_UNSIGNED_INT_24_8_REV ? GL_DEPTH32F_STENCIL8
                                                          : GL_DEPTH24_STENCIL8;
        break;
    case GL_STENCIL_INDEX: sized = GL_STENCIL_INDEX8; break;
    }
    (void)format;
    return gl4a_format_lookup(sized);
}

bool gl4a_format_es_accepts(const struct gl4a_format_info *fmt, GLenum format, GLenum type)
{
    if (fmt->flags & (GL4A_FMT_CPU_DECODE | GL4A_FMT_NATIVE_COMPRESSED))
        return false;
    if (format == fmt->format && type == fmt->type)
        return true;
    if (format != fmt->format)
        return false;
    switch (fmt->es) {
    case GL_R16F: case GL_RG16F: case GL_RGBA16F: case GL_RGB16F:
    case GL_R11F_G11F_B10F: case GL_RGB9_E5:
        return type == GL_FLOAT || type == GL_HALF_FLOAT ||
               (fmt->es == GL_R11F_G11F_B10F && type == GL_UNSIGNED_INT_10F_11F_11F_REV) ||
               (fmt->es == GL_RGB9_E5 && type == GL_UNSIGNED_INT_5_9_9_9_REV);
    case GL_RGB565: return type == GL_UNSIGNED_SHORT_5_6_5;
    case GL_RGBA4: return type == GL_UNSIGNED_SHORT_4_4_4_4;
    case GL_RGB5_A1:
        return type == GL_UNSIGNED_SHORT_5_5_5_1 || type == GL_UNSIGNED_INT_2_10_10_10_REV;
    case GL_DEPTH_COMPONENT16: return type == GL_UNSIGNED_INT;
    }
    return false;
}

size_t gl4a_compressed_size(const struct gl4a_format_info *fmt, int w, int h, int d)
{
    if (!fmt->block_w)
        return 0;
    size_t bw = (w + fmt->block_w - 1) / fmt->block_w, bh = (h + fmt->block_h - 1) / fmt->block_h;
    return bw * bh * fmt->block_bytes * (d > 0 ? d : 1);
}

/* ------------------------------------------------------------ BC1-BC5 decoders */

static void rgb565(uint16_t c, uint8_t *o)
{
    o[0] = (uint8_t)(((c >> 11) & 31) * 255 / 31);
    o[1] = (uint8_t)(((c >> 5) & 63) * 255 / 63);
    o[2] = (uint8_t)((c & 31) * 255 / 31);
}

/* Decodes one BC1 color block into 16 RGBA texels. */
static void bc1_block(const uint8_t *b, uint8_t out[16][4], bool dxt1_alpha)
{
    uint16_t c0 = b[0] | b[1] << 8, c1 = b[2] | b[3] << 8;
    uint8_t pal[4][4];
    rgb565(c0, pal[0]);
    rgb565(c1, pal[1]);
    pal[0][3] = pal[1][3] = 255;
    if (c0 > c1 || !dxt1_alpha) {
        for (int i = 0; i < 3; i++) {
            pal[2][i] = (uint8_t)((2 * pal[0][i] + pal[1][i]) / 3);
            pal[3][i] = (uint8_t)((pal[0][i] + 2 * pal[1][i]) / 3);
        }
        pal[2][3] = pal[3][3] = 255;
    } else {
        for (int i = 0; i < 3; i++) {
            pal[2][i] = (uint8_t)((pal[0][i] + pal[1][i]) / 2);
            pal[3][i] = 0;
        }
        pal[2][3] = 255;
        pal[3][3] = 0;
    }
    uint32_t idx = b[4] | b[5] << 8 | b[6] << 16 | (uint32_t)b[7] << 24;
    for (int i = 0; i < 16; i++)
        memcpy(out[i], pal[(idx >> (2 * i)) & 3], 4);
}

/* Decodes a BC4 (RGTC1) block into 16 values (unsigned or signed). */
static void bc4_block(const uint8_t *b, bool is_signed, int16_t out[16])
{
    int a0 = is_signed ? (int8_t)b[0] : b[0], a1 = is_signed ? (int8_t)b[1] : b[1];
    if (is_signed) {
        if (a0 == -128) a0 = -127;
        if (a1 == -128) a1 = -127;
    }
    int pal[8];
    pal[0] = a0;
    pal[1] = a1;
    if (a0 > a1) {
        for (int i = 1; i < 7; i++)
            pal[i + 1] = ((7 - i) * a0 + i * a1) / 7;
    } else {
        for (int i = 1; i < 5; i++)
            pal[i + 1] = ((5 - i) * a0 + i * a1) / 5;
        pal[6] = is_signed ? -127 : 0;
        pal[7] = is_signed ? 127 : 255;
    }
    uint64_t bits = 0;
    for (int i = 0; i < 6; i++)
        bits |= (uint64_t)b[2 + i] << (8 * i);
    for (int i = 0; i < 16; i++)
        out[i] = (int16_t)pal[(bits >> (3 * i)) & 7];
}

/* Decodes one block into 16 texels of `bpp` bytes each. */
static bool decode_block(GLenum f, const uint8_t *b, uint8_t *texels, int bpp)
{
    uint8_t t8[16][4];
    switch (f) {
    case GL_COMPRESSED_RGBA_BPTC_UNORM:
    case GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM:
        gl4a_bc7_block(b, t8);
        memcpy(texels, t8, sizeof(t8));
        return true;
    case GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT:
    case GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT: {
        uint16_t h[16][4];
        gl4a_bc6h_block(b, f == GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT, h);
        memcpy(texels, h, sizeof(h));
        return true;
    }
    case GL4A_COMPRESSED_RGB_S3TC_DXT1:
    case GL4A_COMPRESSED_SRGB_S3TC_DXT1:
        bc1_block(b, t8, false);
        break;
    case GL4A_COMPRESSED_RGBA_S3TC_DXT1:
    case GL4A_COMPRESSED_SRGB_ALPHA_S3TC_DXT1:
        bc1_block(b, t8, true);
        break;
    case GL4A_COMPRESSED_RGBA_S3TC_DXT3:
    case GL4A_COMPRESSED_SRGB_ALPHA_S3TC_DXT3:
        bc1_block(b + 8, t8, false);
        for (int i = 0; i < 16; i++)
            t8[i][3] = (uint8_t)(((b[i / 2] >> (4 * (i & 1))) & 15) * 17);
        break;
    case GL4A_COMPRESSED_RGBA_S3TC_DXT5:
    case GL4A_COMPRESSED_SRGB_ALPHA_S3TC_DXT5: {
        int16_t a[16];
        bc1_block(b + 8, t8, false);
        bc4_block(b, false, a);
        for (int i = 0; i < 16; i++)
            t8[i][3] = (uint8_t)a[i];
        break;
    }
    case GL_COMPRESSED_RED_RGTC1:
    case GL_COMPRESSED_SIGNED_RED_RGTC1: {
        int16_t r[16];
        bc4_block(b, f == GL_COMPRESSED_SIGNED_RED_RGTC1, r);
        for (int i = 0; i < 16; i++)
            t8[i][0] = (uint8_t)r[i];
        break;
    }
    case GL_COMPRESSED_RG_RGTC2:
    case GL_COMPRESSED_SIGNED_RG_RGTC2: {
        int16_t r[16], g[16];
        bool sgn = f == GL_COMPRESSED_SIGNED_RG_RGTC2;
        bc4_block(b, sgn, r);
        bc4_block(b + 8, sgn, g);
        for (int i = 0; i < 16; i++) {
            t8[i][0] = (uint8_t)r[i];
            t8[i][1] = (uint8_t)g[i];
        }
        break;
    }
    default:
        return false;
    }
    for (int i = 0; i < 16; i++)
        memcpy(texels + i * bpp, t8[i], bpp);
    return true;
}

bool gl4a_decompress(const struct gl4a_format_info *fmt, const void *src, size_t src_size,
                     int w, int h, int d, void *dst)
{
    if (!(fmt->flags & GL4A_FMT_CPU_DECODE))
        return false;
    if (src_size < gl4a_compressed_size(fmt, w, h, d))
        return false;
    int bpp = gl4a_pixel_bytes(fmt->format, fmt->type);
    int bw = (w + 3) / 4, bh = (h + 3) / 4;
    const uint8_t *b = src;
    uint8_t *o = dst;
    uint8_t texels[16 * 16];
    for (int z = 0; z < (d > 0 ? d : 1); z++) {
        uint8_t *slice = o + (size_t)z * w * h * bpp;
        for (int by = 0; by < bh; by++) {
            for (int bx = 0; bx < bw; bx++, b += fmt->block_bytes) {
                if (!decode_block(fmt->gl, b, texels, bpp))
                    return false;
                for (int i = 0; i < 16; i++) {
                    int x = bx * 4 + (i & 3), y = by * 4 + (i >> 2);
                    if (x < w && y < h)
                        memcpy(slice + ((size_t)y * w + x) * bpp, texels + i * bpp, bpp);
                }
            }
        }
    }
    return true;
}

int gl4a_format_app_bits(const struct gl4a_format_info *f, int channel, GLenum *type)
{
    if (!f || channel < 0 || channel > 3)
        return -1;
    int bits;
    switch (f->gl) {
    case GL_R16: case GL_RG16: case GL_RGB16: case GL_RGBA16:
    case GL_R16_SNORM: case GL_RG16_SNORM: case GL_RGB16_SNORM: case GL_RGBA16_SNORM:
        bits = 16;
        break;
    case GL_RGB12: case GL_RGBA12:
        bits = 12;
        break;
    default:
        return -1;
    }
    if (f->es == f->gl)
        return -1; /* stored natively (EXT_texture_norm16) */
    bool snorm = f->gl == GL_R16_SNORM || f->gl == GL_RG16_SNORM || f->gl == GL_RGB16_SNORM ||
                 f->gl == GL_RGBA16_SNORM;
    int comps = gl4a_format_components(f->base);
    bool present = channel < comps || (channel == 3 && comps == 4);
    if (type)
        *type = present ? (snorm ? GL_SIGNED_NORMALIZED : GL_UNSIGNED_NORMALIZED) : GL_NONE;
    return present ? bits : 0;
}
