/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Generic pixel format/type conversion used whenever the ES driver does not
 * accept the format/type combination a desktop application passes. */
#include "pixels.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

int gl4a_format_components(GLenum format)
{
    switch (format) {
    case GL_RED: case GL_GREEN: case GL_BLUE: case GL_ALPHA:
    case GL_RED_INTEGER: case GL_GREEN_INTEGER: case GL_BLUE_INTEGER:
    case GL_DEPTH_COMPONENT: case GL_STENCIL_INDEX:
        return 1;
    case GL_RG: case GL_RG_INTEGER: case GL_DEPTH_STENCIL:
        return 2;
    case GL_LUMINANCE: case GL_LUMINANCE_ALPHA: /* compatibility profile only */
        return gl4a_current && gl4a_current->compat ? (format == GL_LUMINANCE ? 1 : 2) : 0;
    case GL_RGB: case GL_BGR: case GL_RGB_INTEGER: case GL_BGR_INTEGER:
        return 3;
    case GL_RGBA: case GL_BGRA: case GL_RGBA_INTEGER: case GL_BGRA_INTEGER:
        return 4;
    }
    return 0;
}

bool gl4a_pixel_combo_valid(GLenum format, GLenum type)
{
    switch (type) {
    case GL_UNSIGNED_BYTE_3_3_2: case GL_UNSIGNED_BYTE_2_3_3_REV:
    case GL_UNSIGNED_SHORT_5_6_5: case GL_UNSIGNED_SHORT_5_6_5_REV:
        return format == GL_RGB || format == GL_RGB_INTEGER;
    case GL_UNSIGNED_SHORT_4_4_4_4: case GL_UNSIGNED_SHORT_4_4_4_4_REV:
    case GL_UNSIGNED_SHORT_5_5_5_1: case GL_UNSIGNED_SHORT_1_5_5_5_REV:
    case GL_UNSIGNED_INT_8_8_8_8: case GL_UNSIGNED_INT_8_8_8_8_REV:
    case GL_UNSIGNED_INT_10_10_10_2: case GL_UNSIGNED_INT_2_10_10_10_REV:
        return format == GL_RGBA || format == GL_BGRA || format == GL_RGBA_INTEGER ||
               format == GL_BGRA_INTEGER;
    case GL_UNSIGNED_INT_10F_11F_11F_REV: case GL_UNSIGNED_INT_5_9_9_9_REV:
        return format == GL_RGB;
    case GL_UNSIGNED_INT_24_8: case GL_FLOAT_32_UNSIGNED_INT_24_8_REV:
        return format == GL_DEPTH_STENCIL;
    case GL_FLOAT: case GL_HALF_FLOAT:
        return format != GL_DEPTH_STENCIL && format != GL_STENCIL_INDEX &&
               !gl4a_format_is_integer(format);
    default:
        return format != GL_DEPTH_STENCIL;
    }
}

bool gl4a_format_is_integer(GLenum format)
{
    switch (format) {
    case GL_RED_INTEGER: case GL_GREEN_INTEGER: case GL_BLUE_INTEGER: case GL_RG_INTEGER:
    case GL_RGB_INTEGER: case GL_BGR_INTEGER: case GL_RGBA_INTEGER: case GL_BGRA_INTEGER:
    case GL_STENCIL_INDEX:
        return true;
    }
    return false;
}

bool gl4a_type_is_packed(GLenum type)
{
    switch (type) {
    case GL_UNSIGNED_BYTE_3_3_2: case GL_UNSIGNED_BYTE_2_3_3_REV:
    case GL_UNSIGNED_SHORT_5_6_5: case GL_UNSIGNED_SHORT_5_6_5_REV:
    case GL_UNSIGNED_SHORT_4_4_4_4: case GL_UNSIGNED_SHORT_4_4_4_4_REV:
    case GL_UNSIGNED_SHORT_5_5_5_1: case GL_UNSIGNED_SHORT_1_5_5_5_REV:
    case GL_UNSIGNED_INT_8_8_8_8: case GL_UNSIGNED_INT_8_8_8_8_REV:
    case GL_UNSIGNED_INT_10_10_10_2: case GL_UNSIGNED_INT_2_10_10_10_REV:
    case GL_UNSIGNED_INT_10F_11F_11F_REV: case GL_UNSIGNED_INT_5_9_9_9_REV:
    case GL_UNSIGNED_INT_24_8: case GL_FLOAT_32_UNSIGNED_INT_24_8_REV:
        return true;
    }
    return false;
}

int gl4a_type_bytes(GLenum type)
{
    switch (type) {
    case GL_UNSIGNED_BYTE: case GL_BYTE: case GL_UNSIGNED_BYTE_3_3_2:
    case GL_UNSIGNED_BYTE_2_3_3_REV:
        return 1;
    case GL_UNSIGNED_SHORT: case GL_SHORT: case GL_HALF_FLOAT:
    case GL_UNSIGNED_SHORT_5_6_5: case GL_UNSIGNED_SHORT_5_6_5_REV:
    case GL_UNSIGNED_SHORT_4_4_4_4: case GL_UNSIGNED_SHORT_4_4_4_4_REV:
    case GL_UNSIGNED_SHORT_5_5_5_1: case GL_UNSIGNED_SHORT_1_5_5_5_REV:
        return 2;
    case GL_UNSIGNED_INT: case GL_INT: case GL_FLOAT:
    case GL_UNSIGNED_INT_8_8_8_8: case GL_UNSIGNED_INT_8_8_8_8_REV:
    case GL_UNSIGNED_INT_10_10_10_2: case GL_UNSIGNED_INT_2_10_10_10_REV:
    case GL_UNSIGNED_INT_10F_11F_11F_REV: case GL_UNSIGNED_INT_5_9_9_9_REV:
    case GL_UNSIGNED_INT_24_8:
        return 4;
    case GL_FLOAT_32_UNSIGNED_INT_24_8_REV:
        return 8;
    }
    return 0;
}

int gl4a_pixel_bytes(GLenum format, GLenum type)
{
    int n = gl4a_format_components(format);
    int b = gl4a_type_bytes(type);
    if (!n || !b)
        return 0;
    if (gl4a_type_is_packed(type))
        return b;
    if (format == GL_DEPTH_STENCIL)
        return 0; /* needs a packed type */
    return n * b;
}

size_t gl4a_image_layout(const struct gl4a_pixel_store *ps, GLenum format, GLenum type, int w,
                         int h, int d, size_t *row, size_t *image, size_t *total)
{
    int bpp = gl4a_pixel_bytes(format, type);
    int elem = gl4a_type_is_packed(type) ? bpp : gl4a_type_bytes(type);
    int row_px = ps->row_length > 0 ? ps->row_length : w;
    int img_rows = ps->image_height > 0 ? ps->image_height : h;
    size_t r = (size_t)row_px * bpp;
    int a = ps->alignment > 0 ? ps->alignment : 1;
    if (elem < a)
        r = (r + a - 1) / a * a;
    size_t im = r * img_rows;
    size_t off = (size_t)ps->skip_images * im + (size_t)ps->skip_rows * r +
                 (size_t)ps->skip_pixels * bpp;
    if (row)
        *row = r;
    if (image)
        *image = im;
    if (total) {
        if (w <= 0 || h <= 0 || d <= 0)
            *total = 0;
        else
            *total = off + (size_t)(d - 1) * im + (size_t)(h - 1) * r + (size_t)w * bpp;
    }
    return off;
}

/* ------------------------------------------------------------ half floats */

uint16_t gl4a_float_to_half(float f)
{
    union { float f; uint32_t u; } v = { f };
    uint32_t u = v.u;
    uint32_t sign = (u >> 16) & 0x8000;
    int32_t exp = ((u >> 23) & 0xff) - 127 + 15;
    uint32_t mant = u & 0x7fffff;
    if (((u >> 23) & 0xff) == 0xff)
        return sign | 0x7c00 | (mant ? 0x200 : 0);
    if (exp >= 31)
        return sign | 0x7c00;
    if (exp <= 0) {
        if (exp < -10)
            return sign;
        mant |= 0x800000;
        uint32_t shift = 14 - exp;
        uint32_t h = mant >> shift;
        if ((mant >> (shift - 1)) & 1)
            h++;
        return sign | h;
    }
    uint32_t h = sign | (exp << 10) | (mant >> 13);
    if (mant & 0x1000)
        h++; /* round half up */
    return h;
}

float gl4a_half_to_float(uint16_t h)
{
    uint32_t sign = (uint32_t)(h & 0x8000) << 16;
    uint32_t exp = (h >> 10) & 0x1f;
    uint32_t mant = h & 0x3ff;
    union { uint32_t u; float f; } v;
    if (exp == 0) {
        if (!mant) {
            v.u = sign;
            return v.f;
        }
        while (!(mant & 0x400)) {
            mant <<= 1;
            exp--;
        }
        exp++;
        mant &= 0x3ff;
    } else if (exp == 31) {
        v.u = sign | 0x7f800000 | (mant << 13);
        return v.f;
    }
    v.u = sign | ((exp + 112) << 23) | (mant << 13);
    return v.f;
}

static float uf11_to_float(uint32_t v, int mbits)
{
    uint32_t exp = v >> mbits, mant = v & ((1u << mbits) - 1);
    if (exp == 0)
        return ldexpf((float)mant, -14 - mbits);
    if (exp == 31)
        return mant ? NAN : INFINITY;
    return ldexpf(1.0f + (float)mant / (1 << mbits), (int)exp - 15);
}

static uint32_t float_to_uf(float f, int mbits)
{
    if (!(f > 0))
        return 0;
    if (isinf(f))
        return 31u << mbits;
    int e;
    float m = frexpf(f, &e); /* f = m * 2^e, m in [0.5,1) */
    int exp = e - 1 + 15;
    if (exp >= 31)
        return (30u << mbits) | ((1u << mbits) - 1);
    if (exp <= 0) {
        uint32_t mant = (uint32_t)lrintf(ldexpf(f, 14 + mbits));
        return mant > ((1u << mbits) - 1) ? (1u << mbits) : mant;
    }
    uint32_t mant = (uint32_t)lrintf((m * 2.0f - 1.0f) * (1 << mbits));
    if (mant >= (1u << mbits)) {
        mant = 0;
        exp++;
    }
    return ((uint32_t)exp << mbits) | mant;
}

static void rgb9e5_to_float(uint32_t v, float *out)
{
    int e = (int)(v >> 27) - 15 - 9;
    out[0] = ldexpf((float)(v & 0x1ff), e);
    out[1] = ldexpf((float)((v >> 9) & 0x1ff), e);
    out[2] = ldexpf((float)((v >> 18) & 0x1ff), e);
}

static uint32_t float_to_rgb9e5(const float *in)
{
    const float maxv = (511.0f / 512.0f) * 65536.0f;
    float r = fminf(fmaxf(in[0], 0), maxv), g = fminf(fmaxf(in[1], 0), maxv),
          b = fminf(fmaxf(in[2], 0), maxv);
    float m = fmaxf(r, fmaxf(g, b));
    int e = m > 0 ? (int)floorf(log2f(m)) + 1 : 0;
    int exp = GL4A_MAX(-16, e) + 15;
    if (exp < 0)
        exp = 0;
    float scale = ldexpf(1.0f, exp - 15 - 9);
    if ((int)lrintf(m / scale) == 512) {
        exp++;
        scale *= 2;
    }
    return ((uint32_t)exp << 27) | ((uint32_t)lrintf(b / scale) << 18) |
           ((uint32_t)lrintf(g / scale) << 9) | (uint32_t)lrintf(r / scale);
}

/* ------------------------------------------------------------ component order */

/* Maps a format to the RGBA slot of each of its components. */
static int comp_slots(GLenum format, int slots[4])
{
    switch (format) {
    case GL_RED: case GL_RED_INTEGER: case GL_DEPTH_COMPONENT: case GL_STENCIL_INDEX:
        slots[0] = 0; return 1;
    case GL_GREEN: case GL_GREEN_INTEGER: slots[0] = 1; return 1;
    case GL_BLUE: case GL_BLUE_INTEGER: slots[0] = 2; return 1;
    case GL_ALPHA: slots[0] = 3; return 1;
    case GL_LUMINANCE: slots[0] = 0; return 1; /* replicated to G and B after unpacking */
    case GL_LUMINANCE_ALPHA: slots[0] = 0; slots[1] = 3; return 2;
    case GL_RG: case GL_RG_INTEGER: case GL_DEPTH_STENCIL: slots[0] = 0; slots[1] = 1; return 2;
    case GL_RGB: case GL_RGB_INTEGER: slots[0] = 0; slots[1] = 1; slots[2] = 2; return 3;
    case GL_BGR: case GL_BGR_INTEGER: slots[0] = 2; slots[1] = 1; slots[2] = 0; return 3;
    case GL_RGBA: case GL_RGBA_INTEGER:
        slots[0] = 0; slots[1] = 1; slots[2] = 2; slots[3] = 3; return 4;
    case GL_BGRA: case GL_BGRA_INTEGER:
        slots[0] = 2; slots[1] = 1; slots[2] = 0; slots[3] = 3; return 4;
    }
    return 0;
}

/* Packed type bit layouts: component bit widths listed from the MSB down
 * (non-REV) or from the LSB up (REV). */
struct packed_desc { int n; int bits[4]; bool rev; };

static bool packed_layout(GLenum type, struct packed_desc *p)
{
    switch (type) {
    case GL_UNSIGNED_BYTE_3_3_2: *p = (struct packed_desc){ 3, { 3, 3, 2 }, false }; return true;
    case GL_UNSIGNED_BYTE_2_3_3_REV: *p = (struct packed_desc){ 3, { 3, 3, 2 }, true }; return true;
    case GL_UNSIGNED_SHORT_5_6_5: *p = (struct packed_desc){ 3, { 5, 6, 5 }, false }; return true;
    case GL_UNSIGNED_SHORT_5_6_5_REV: *p = (struct packed_desc){ 3, { 5, 6, 5 }, true }; return true;
    case GL_UNSIGNED_SHORT_4_4_4_4: *p = (struct packed_desc){ 4, { 4, 4, 4, 4 }, false }; return true;
    case GL_UNSIGNED_SHORT_4_4_4_4_REV: *p = (struct packed_desc){ 4, { 4, 4, 4, 4 }, true }; return true;
    case GL_UNSIGNED_SHORT_5_5_5_1: *p = (struct packed_desc){ 4, { 5, 5, 5, 1 }, false }; return true;
    case GL_UNSIGNED_SHORT_1_5_5_5_REV: *p = (struct packed_desc){ 4, { 5, 5, 5, 1 }, true }; return true;
    case GL_UNSIGNED_INT_8_8_8_8: *p = (struct packed_desc){ 4, { 8, 8, 8, 8 }, false }; return true;
    case GL_UNSIGNED_INT_8_8_8_8_REV: *p = (struct packed_desc){ 4, { 8, 8, 8, 8 }, true }; return true;
    case GL_UNSIGNED_INT_10_10_10_2: *p = (struct packed_desc){ 4, { 10, 10, 10, 2 }, false }; return true;
    case GL_UNSIGNED_INT_2_10_10_10_REV: *p = (struct packed_desc){ 4, { 10, 10, 10, 2 }, true }; return true;
    }
    return false;
}

static uint32_t load_packed(const uint8_t *p, int bytes, bool swap)
{
    uint32_t v = 0;
    if (bytes == 1)
        return p[0];
    if (bytes == 2) {
        uint16_t s;
        memcpy(&s, p, 2);
        return swap ? __builtin_bswap16(s) : s;
    }
    memcpy(&v, p, 4);
    return swap ? __builtin_bswap32(v) : v;
}

static void store_packed(uint8_t *p, int bytes, uint32_t v)
{
    if (bytes == 1)
        p[0] = (uint8_t)v;
    else if (bytes == 2) {
        uint16_t s = (uint16_t)v;
        memcpy(p, &s, 2);
    } else
        memcpy(p, &v, 4);
}

/* Extracts the packed fields in component order. */
static void unpack_fields(uint32_t v, const struct packed_desc *pd, int total_bits, uint32_t *out)
{
    if (pd->rev) {
        int shift = 0;
        for (int i = 0; i < pd->n; i++) {
            out[i] = (v >> shift) & ((1u << pd->bits[i]) - 1);
            shift += pd->bits[i];
        }
    } else {
        int shift = total_bits;
        for (int i = 0; i < pd->n; i++) {
            shift -= pd->bits[i];
            out[i] = (v >> shift) & ((1u << pd->bits[i]) - 1);
        }
    }
}

static uint32_t pack_fields(const uint32_t *in, const struct packed_desc *pd, int total_bits)
{
    uint32_t v = 0;
    if (pd->rev) {
        int shift = 0;
        for (int i = 0; i < pd->n; i++) {
            v |= (in[i] & ((1u << pd->bits[i]) - 1)) << shift;
            shift += pd->bits[i];
        }
    } else {
        int shift = total_bits;
        for (int i = 0; i < pd->n; i++) {
            shift -= pd->bits[i];
            v |= (in[i] & ((1u << pd->bits[i]) - 1)) << shift;
        }
    }
    return v;
}

/* ------------------------------------------------------------ float path */

static float load_scalar_f(const uint8_t *p, GLenum type, bool swap)
{
    switch (type) {
    case GL_UNSIGNED_BYTE: return p[0] / 255.0f;
    case GL_BYTE: return fmaxf((int8_t)p[0] / 127.0f, -1.0f);
    case GL_UNSIGNED_SHORT: return load_packed(p, 2, swap) / 65535.0f;
    case GL_SHORT: return fmaxf((int16_t)load_packed(p, 2, swap) / 32767.0f, -1.0f);
    case GL_UNSIGNED_INT: return (float)(load_packed(p, 4, swap) / 4294967295.0);
    case GL_INT: return (float)fmax((int32_t)load_packed(p, 4, swap) / 2147483647.0, -1.0);
    case GL_HALF_FLOAT: return gl4a_half_to_float((uint16_t)load_packed(p, 2, swap));
    case GL_FLOAT: {
        union { uint32_t u; float f; } v = { load_packed(p, 4, swap) };
        return v.f;
    }
    }
    return 0;
}

static void store_scalar_f(uint8_t *p, GLenum type, float f)
{
    float c = f < 0 ? 0 : f > 1 ? 1 : f;
    float s = f < -1 ? -1 : f > 1 ? 1 : f;
    switch (type) {
    case GL_UNSIGNED_BYTE: p[0] = (uint8_t)lrintf(c * 255.0f); break;
    case GL_BYTE: p[0] = (uint8_t)(int8_t)lrintf(s * 127.0f); break;
    case GL_UNSIGNED_SHORT: store_packed(p, 2, (uint32_t)lrintf(c * 65535.0f)); break;
    case GL_SHORT: store_packed(p, 2, (uint16_t)(int16_t)lrintf(s * 32767.0f)); break;
    case GL_UNSIGNED_INT: store_packed(p, 4, (uint32_t)llrint(c * 4294967295.0)); break;
    case GL_INT: store_packed(p, 4, (uint32_t)(int32_t)llrint(s * 2147483647.0)); break;
    case GL_HALF_FLOAT: store_packed(p, 2, gl4a_float_to_half(f)); break;
    case GL_FLOAT: memcpy(p, &f, 4); break;
    }
}

static void unpack_row_f(const uint8_t *src, GLenum format, GLenum type, int w, bool swap,
                         float *out)
{
    int slots[4];
    int n = comp_slots(format, slots);
    int bpp = gl4a_pixel_bytes(format, type);
    struct packed_desc pd;
    for (int x = 0; x < w; x++, src += bpp, out += 4) {
        out[0] = out[1] = out[2] = 0.0f;
        out[3] = 1.0f;
        if (packed_layout(type, &pd)) {
            uint32_t f[4];
            int bytes = gl4a_type_bytes(type);
            unpack_fields(load_packed(src, bytes, swap), &pd, bytes * 8, f);
            for (int i = 0; i < pd.n && i < n; i++)
                out[slots[i]] = (float)f[i] / (float)((1u << pd.bits[i]) - 1);
        } else if (type == GL_UNSIGNED_INT_10F_11F_11F_REV) {
            uint32_t v = load_packed(src, 4, swap);
            out[0] = uf11_to_float(v & 0x7ff, 6);
            out[1] = uf11_to_float((v >> 11) & 0x7ff, 6);
            out[2] = uf11_to_float(v >> 22, 5);
        } else if (type == GL_UNSIGNED_INT_5_9_9_9_REV) {
            rgb9e5_to_float(load_packed(src, 4, swap), out);
        } else if (type == GL_UNSIGNED_INT_24_8) {
            uint32_t v = load_packed(src, 4, swap);
            out[0] = (float)((v >> 8) / 16777215.0);
            out[1] = (float)(v & 0xff);
        } else if (type == GL_FLOAT_32_UNSIGNED_INT_24_8_REV) {
            union { uint32_t u; float f; } d = { load_packed(src, 4, swap) };
            out[0] = d.f;
            out[1] = (float)(load_packed(src + 4, 4, swap) & 0xff);
        } else {
            int eb = gl4a_type_bytes(type);
            for (int i = 0; i < n; i++)
                out[slots[i]] = load_scalar_f(src + i * eb, type, swap);
        }
    }
}

static void pack_row_f(const float *in, GLenum format, GLenum type, int w, uint8_t *dst)
{
    int slots[4];
    int n = comp_slots(format, slots);
    int bpp = gl4a_pixel_bytes(format, type);
    struct packed_desc pd;
    for (int x = 0; x < w; x++, dst += bpp, in += 4) {
        if (packed_layout(type, &pd)) {
            uint32_t f[4] = { 0 };
            int bytes = gl4a_type_bytes(type);
            for (int i = 0; i < pd.n && i < n; i++) {
                float c = in[slots[i]];
                c = c < 0 ? 0 : c > 1 ? 1 : c;
                f[i] = (uint32_t)lrintf(c * (float)((1u << pd.bits[i]) - 1));
            }
            store_packed(dst, bytes, pack_fields(f, &pd, bytes * 8));
        } else if (type == GL_UNSIGNED_INT_10F_11F_11F_REV) {
            store_packed(dst, 4, float_to_uf(in[0], 6) | (float_to_uf(in[1], 6) << 11) |
                                     (float_to_uf(in[2], 5) << 22));
        } else if (type == GL_UNSIGNED_INT_5_9_9_9_REV) {
            store_packed(dst, 4, float_to_rgb9e5(in));
        } else if (type == GL_UNSIGNED_INT_24_8) {
            float dd = in[0] < 0 ? 0 : in[0] > 1 ? 1 : in[0];
            uint32_t d = (uint32_t)llrint(dd * 16777215.0);
            store_packed(dst, 4, (d << 8) | ((uint32_t)lrintf(in[1]) & 0xff));
        } else if (type == GL_FLOAT_32_UNSIGNED_INT_24_8_REV) {
            float dd = in[0] < 0 ? 0 : in[0] > 1 ? 1 : in[0];
            memcpy(dst, &dd, 4);
            store_packed(dst + 4, 4, (uint32_t)lrintf(in[1]) & 0xff);
        } else {
            int eb = gl4a_type_bytes(type);
            for (int i = 0; i < n; i++)
                store_scalar_f(dst + i * eb, type, in[slots[i]]);
        }
    }
}

/* ------------------------------------------------------------ integer path */

static int64_t load_scalar_i(const uint8_t *p, GLenum type, bool swap)
{
    switch (type) {
    case GL_UNSIGNED_BYTE: return p[0];
    case GL_BYTE: return (int8_t)p[0];
    case GL_UNSIGNED_SHORT: return (uint16_t)load_packed(p, 2, swap);
    case GL_SHORT: return (int16_t)load_packed(p, 2, swap);
    case GL_UNSIGNED_INT: return load_packed(p, 4, swap);
    case GL_INT: return (int32_t)load_packed(p, 4, swap);
    }
    return 0;
}

static void store_scalar_i(uint8_t *p, GLenum type, int64_t v)
{
#define CLAMP(lo, hi) (v < (lo) ? (lo) : v > (hi) ? (hi) : v)
    switch (type) {
    case GL_UNSIGNED_BYTE: p[0] = (uint8_t)CLAMP(0, 255); break;
    case GL_BYTE: p[0] = (uint8_t)(int8_t)CLAMP(-128, 127); break;
    case GL_UNSIGNED_SHORT: store_packed(p, 2, (uint32_t)CLAMP(0, 65535)); break;
    case GL_SHORT: store_packed(p, 2, (uint16_t)(int16_t)CLAMP(-32768, 32767)); break;
    case GL_UNSIGNED_INT: store_packed(p, 4, (uint32_t)CLAMP(0, 4294967295LL)); break;
    case GL_INT: store_packed(p, 4, (uint32_t)(int32_t)CLAMP(-2147483648LL, 2147483647LL)); break;
    }
#undef CLAMP
}

static void unpack_row_i(const uint8_t *src, GLenum format, GLenum type, int w, bool swap,
                         int64_t *out)
{
    int slots[4];
    int n = comp_slots(format, slots);
    int bpp = gl4a_pixel_bytes(format, type);
    struct packed_desc pd;
    for (int x = 0; x < w; x++, src += bpp, out += 4) {
        out[0] = out[1] = out[2] = 0;
        out[3] = 1;
        if (packed_layout(type, &pd)) {
            uint32_t f[4];
            int bytes = gl4a_type_bytes(type);
            unpack_fields(load_packed(src, bytes, swap), &pd, bytes * 8, f);
            for (int i = 0; i < pd.n && i < n; i++)
                out[slots[i]] = f[i];
        } else {
            int eb = gl4a_type_bytes(type);
            for (int i = 0; i < n; i++)
                out[slots[i]] = load_scalar_i(src + i * eb, type, swap);
        }
    }
}

static void pack_row_i(const int64_t *in, GLenum format, GLenum type, int w, uint8_t *dst)
{
    int slots[4];
    int n = comp_slots(format, slots);
    int bpp = gl4a_pixel_bytes(format, type);
    struct packed_desc pd;
    for (int x = 0; x < w; x++, dst += bpp, in += 4) {
        if (packed_layout(type, &pd)) {
            uint32_t f[4] = { 0 };
            int bytes = gl4a_type_bytes(type);
            for (int i = 0; i < pd.n && i < n; i++) {
                int64_t v = in[slots[i]], max = (1ll << pd.bits[i]) - 1;
                f[i] = (uint32_t)(v < 0 ? 0 : v > max ? max : v);
            }
            store_packed(dst, bytes, pack_fields(f, &pd, bytes * 8));
        } else {
            int eb = gl4a_type_bytes(type);
            for (int i = 0; i < n; i++)
                store_scalar_i(dst + i * eb, type, in[slots[i]]);
        }
    }
}

/* ------------------------------------------------------------ 8-bit fast paths */

/* Byte layout of 8-bit-per-channel formats: bytes per pixel and the byte index of
 * each RGBA channel (-1 if absent). Packed 8_8_8_8 types are described for a
 * little-endian host. */
struct byte_layout {
    int n;
    int ch[4];
    bool integer;
};

static bool byte_layout(GLenum format, GLenum type, struct byte_layout *l)
{
    bool integer = gl4a_format_is_integer(format);
    GLenum f = format;
    switch (format) {
    case GL_RGBA_INTEGER: f = GL_RGBA; break;
    case GL_BGRA_INTEGER: f = GL_BGRA; break;
    case GL_RGB_INTEGER: f = GL_RGB; break;
    case GL_BGR_INTEGER: f = GL_BGR; break;
    case GL_RG_INTEGER: f = GL_RG; break;
    case GL_RED_INTEGER: f = GL_RED; break;
    }
    struct byte_layout r = { 0, { -1, -1, -1, -1 }, integer };
    if (type == GL_UNSIGNED_BYTE) {
        switch (f) {
        case GL_RGBA: r = (struct byte_layout){ 4, { 0, 1, 2, 3 }, integer }; break;
        case GL_BGRA: r = (struct byte_layout){ 4, { 2, 1, 0, 3 }, integer }; break;
        case GL_RGB: r = (struct byte_layout){ 3, { 0, 1, 2, -1 }, integer }; break;
        case GL_BGR: r = (struct byte_layout){ 3, { 2, 1, 0, -1 }, integer }; break;
        case GL_RG: r = (struct byte_layout){ 2, { 0, 1, -1, -1 }, integer }; break;
        case GL_RED: r = (struct byte_layout){ 1, { 0, -1, -1, -1 }, integer }; break;
        default: return false;
        }
    } else if (type == GL_UNSIGNED_INT_8_8_8_8_REV) {
        if (f == GL_RGBA) r = (struct byte_layout){ 4, { 0, 1, 2, 3 }, integer };
        else if (f == GL_BGRA) r = (struct byte_layout){ 4, { 2, 1, 0, 3 }, integer };
        else return false;
    } else if (type == GL_UNSIGNED_INT_8_8_8_8) {
        if (f == GL_RGBA) r = (struct byte_layout){ 4, { 3, 2, 1, 0 }, integer };
        else if (f == GL_BGRA) r = (struct byte_layout){ 4, { 1, 2, 3, 0 }, integer };
        else return false;
    } else {
        return false;
    }
    *l = r;
    return true;
}

static bool convert_bytes(const struct gl4a_image *src, struct gl4a_image *dst, int w, int h,
                          int d)
{
    struct byte_layout sl, dl;
    if (src->format == GL_LUMINANCE || src->format == GL_LUMINANCE_ALPHA)
        return false; /* luminance is replicated (float path) */
    if (src->swap_bytes && (src->type == GL_UNSIGNED_INT_8_8_8_8 ||
                            src->type == GL_UNSIGNED_INT_8_8_8_8_REV))
        return false;
    if (!byte_layout(src->format, src->type, &sl) || !byte_layout(dst->format, dst->type, &dl) ||
        sl.integer != dl.integer)
        return false;
    uint8_t fill[4] = { 0, 0, 0, (uint8_t)(sl.integer ? 1 : 255) };
    bool swap_rb = sl.n == 4 && dl.n == 4 && sl.ch[0] == dl.ch[2] && sl.ch[2] == dl.ch[0] &&
                   sl.ch[1] == dl.ch[1] && sl.ch[3] == dl.ch[3];
    for (int z = 0; z < d; z++) {
        for (int y = 0; y < h; y++) {
            const uint8_t *sp = (const uint8_t *)src->data + z * src->image_stride + y * src->row_stride;
            uint8_t *dp = (uint8_t *)dst->data + z * dst->image_stride + y * dst->row_stride;
            if (swap_rb && sl.ch[1] == 1 && sl.ch[3] == 3) {
                /* RGBA <-> BGRA: swap bytes 0 and 2 of each 32-bit pixel (vectorizes) */
                for (int x = 0; x < w; x++) {
                    uint32_t v;
                    memcpy(&v, sp + 4 * x, 4);
                    v = (v & 0xff00ff00u) | ((v >> 16) & 0xffu) | ((v & 0xffu) << 16);
                    memcpy(dp + 4 * x, &v, 4);
                }
            } else if (sl.n == 3 && dl.n == 4 && dl.ch[0] == 0 && dl.ch[1] == 1 && dl.ch[2] == 2) {
                /* RGB / BGR -> RGBA */
                int r = sl.ch[0], b = sl.ch[2];
                for (int x = 0; x < w; x++, sp += 3, dp += 4) {
                    dp[0] = sp[r];
                    dp[1] = sp[1];
                    dp[2] = sp[b];
                    dp[3] = fill[3];
                }
            } else if (sl.n == 4 && dl.n == 3 && sl.ch[0] == 0 && sl.ch[1] == 1 && sl.ch[2] == 2) {
                /* RGBA -> RGB / BGR (readback) */
                int r = dl.ch[0], b = dl.ch[2];
                for (int x = 0; x < w; x++, sp += 4, dp += 3) {
                    dp[r] = sp[0];
                    dp[1] = sp[1];
                    dp[b] = sp[2];
                }
            } else {
                for (int x = 0; x < w; x++, sp += sl.n, dp += dl.n)
                    for (int c = 0; c < 4; c++)
                        if (dl.ch[c] >= 0)
                            dp[dl.ch[c]] = sl.ch[c] >= 0 ? sp[sl.ch[c]] : fill[c];
            }
        }
    }
    return true;
}

/* ------------------------------------------------------------ driver */

bool gl4a_convert_image(const struct gl4a_image *src, struct gl4a_image *dst, int w, int h,
                        int d)
{
    if (w <= 0 || h <= 0 || d <= 0)
        return true;
    if (!gl4a_pixel_bytes(src->format, src->type) || !gl4a_pixel_bytes(dst->format, dst->type))
        return false;
    bool src_int = gl4a_format_is_integer(src->format);
    bool dst_int = gl4a_format_is_integer(dst->format);
    if (!(src->format == dst->format && src->type == dst->type && !src->swap_bytes) &&
        convert_bytes(src, dst, w, h, d))
        return true;
    /* Same layout: plain copy. */
    if (src->format == dst->format && src->type == dst->type && !src->swap_bytes) {
        size_t row_bytes = (size_t)w * gl4a_pixel_bytes(src->format, src->type);
        for (int z = 0; z < d; z++)
            for (int y = 0; y < h; y++)
                memcpy((uint8_t *)dst->data + z * dst->image_stride + y * dst->row_stride,
                       (const uint8_t *)src->data + z * src->image_stride + y * src->row_stride,
                       row_bytes);
        return true;
    }
    if (src_int && dst_int) {
        int64_t *tmp = malloc(sizeof(int64_t) * 4 * w);
        if (!tmp)
            return false;
        for (int z = 0; z < d; z++)
            for (int y = 0; y < h; y++) {
                unpack_row_i((const uint8_t *)src->data + z * src->image_stride +
                                 y * src->row_stride,
                             src->format, src->type, w, src->swap_bytes, tmp);
                pack_row_i(tmp, dst->format, dst->type, w,
                           (uint8_t *)dst->data + z * dst->image_stride + y * dst->row_stride);
            }
        free(tmp);
        return true;
    }
    /* Stencil index participates in the float path as a plain number. */
    if ((src_int && src->format != GL_STENCIL_INDEX) ||
        (dst_int && dst->format != GL_STENCIL_INDEX))
        return false;
    float *tmp = malloc(sizeof(float) * 4 * w);
    if (!tmp)
        return false;
    for (int z = 0; z < d; z++)
        for (int y = 0; y < h; y++) {
            unpack_row_f((const uint8_t *)src->data + z * src->image_stride + y * src->row_stride,
                         src->format, src->type, w, src->swap_bytes, tmp);
            if (src->format == GL_LUMINANCE || src->format == GL_LUMINANCE_ALPHA)
                for (int x = 0; x < w; x++)
                    tmp[4 * x + 1] = tmp[4 * x + 2] = tmp[4 * x];
            pack_row_f(tmp, dst->format, dst->type, w,
                       (uint8_t *)dst->data + z * dst->image_stride + y * dst->row_stride);
        }
    free(tmp);
    return true;
}
