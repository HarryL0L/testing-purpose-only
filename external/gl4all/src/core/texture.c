/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Textures: target emulation (1D, 1D array, rectangle), internal format mapping,
 * client pixel conversion, proxies, readback (glGetTexImage / glReadPixels). */
#include "gl4a_internal.h"
#include "formats.h"
#include "pixels.h"
#include "helpers.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define GL4A_TEXTURE_BORDER_COLOR 0x1004
#define GL4A_CLAMP 0x2900

/* ------------------------------------------------------------ targets */

GLenum gl4a_es_tex_target(GLenum target)
{
    switch (target) {
    case GL_TEXTURE_1D:
    case GL_TEXTURE_RECTANGLE:
        return GL_TEXTURE_2D;
    case GL_TEXTURE_1D_ARRAY:
        return GL_TEXTURE_2D_ARRAY;
    }
    return target;
}

int gl4a_tex_slot(GLenum target)
{
    switch (target) {
    case GL_TEXTURE_1D: return GL4A_SLOT_1D;
    case GL_TEXTURE_2D: return GL4A_SLOT_2D;
    case GL_TEXTURE_3D: return GL4A_SLOT_3D;
    case GL_TEXTURE_1D_ARRAY: return GL4A_SLOT_1D_ARRAY;
    case GL_TEXTURE_2D_ARRAY: return GL4A_SLOT_2D_ARRAY;
    case GL_TEXTURE_RECTANGLE: return GL4A_SLOT_RECT;
    case GL_TEXTURE_CUBE_MAP:
    case GL_TEXTURE_CUBE_MAP_POSITIVE_X: case GL_TEXTURE_CUBE_MAP_NEGATIVE_X:
    case GL_TEXTURE_CUBE_MAP_POSITIVE_Y: case GL_TEXTURE_CUBE_MAP_NEGATIVE_Y:
    case GL_TEXTURE_CUBE_MAP_POSITIVE_Z: case GL_TEXTURE_CUBE_MAP_NEGATIVE_Z:
        return GL4A_SLOT_CUBE;
    case GL_TEXTURE_CUBE_MAP_ARRAY: return GL4A_SLOT_CUBE_ARRAY;
    case GL_TEXTURE_BUFFER: return GL4A_SLOT_BUFFER;
    case GL_TEXTURE_2D_MULTISAMPLE: return GL4A_SLOT_2D_MS;
    case GL_TEXTURE_2D_MULTISAMPLE_ARRAY: return GL4A_SLOT_2D_MS_ARRAY;
    }
    return -1;
}

static bool is_cube_face(GLenum t)
{
    return t >= GL_TEXTURE_CUBE_MAP_POSITIVE_X && t <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z;
}

static bool is_proxy(GLenum t)
{
    switch (t) {
    case GL_PROXY_TEXTURE_1D: case GL_PROXY_TEXTURE_2D: case GL_PROXY_TEXTURE_3D:
    case GL_PROXY_TEXTURE_1D_ARRAY: case GL_PROXY_TEXTURE_2D_ARRAY:
    case GL_PROXY_TEXTURE_RECTANGLE: case GL_PROXY_TEXTURE_CUBE_MAP:
    case GL_PROXY_TEXTURE_CUBE_MAP_ARRAY: case GL_PROXY_TEXTURE_2D_MULTISAMPLE:
    case GL_PROXY_TEXTURE_2D_MULTISAMPLE_ARRAY:
        return true;
    }
    return false;
}

struct gl4a_texture *gl4a_texture_get(GLuint name, bool create)
{
    if (!name)
        return NULL;
    pthread_mutex_lock(&gl4a_objs.lock);
    struct gl4a_texture *t = gl4a_map_get(&gl4a_objs.textures, name);
    if (!t && create) {
        t = calloc(1, sizeof(*t));
        t->name = name;
        t->max_level = 1000;
        gl4a_map_put(&gl4a_objs.textures, name, t);
    }
    pthread_mutex_unlock(&gl4a_objs.lock);
    return t;
}

/* Mipmap levels a texture's samplers can access (textureQueryLevels). */
GLint gl4a_texture_levels(const struct gl4a_texture *t)
{
    if (t->is_view)
        return (GLint)t->view_num_levels;
    if (t->target == GL_TEXTURE_RECTANGLE || t->target == GL_TEXTURE_BUFFER || t->samples)
        return 1;
    GLint size = t->kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY ? t->width : GL4A_MAX(t->width, t->height);
    if (t->es_target == GL_TEXTURE_3D)
        size = GL4A_MAX(size, t->depth);
    GLint base = t->base_level, top = 0;
    while ((size >> (top + 1)) > 0)
        top++;
    if (t->immutable)
        top = GL4A_MIN(top, t->immutable_levels - 1);
    top = GL4A_MIN(top, t->max_level);
    return top >= base ? top - base + 1 : 0;
}

struct gl4a_texture *gl4a_bound_texture(struct gl4a_context *ctx, GLenum target)
{
    int slot = gl4a_tex_slot(target);
    if (slot < 0)
        return NULL;
    return gl4a_texture_get(ctx->tex_bindings[ctx->active_unit][slot], false);
}

/* Default texture objects (name 0) get a static descriptor per slot. */
/* Pixel transfer format against a texture's format (GL_INVALID_OPERATION rules of
 * glTexImage*, glTexSubImage* and glGetTexImage). */
static bool transfer_valid(struct gl4a_context *ctx, const struct gl4a_format_info *fmt,
                           GLenum format, GLenum type, bool get, const char *what)
{
    bool ok = gl4a_pixel_combo_valid(format, type);
    if (ok && fmt) {
        bool depth = fmt->flags & GL4A_FMT_DEPTH, stencil = fmt->flags & GL4A_FMT_STENCIL;
        bool ds_format = format == GL_DEPTH_COMPONENT || format == GL_DEPTH_STENCIL ||
                         format == GL_STENCIL_INDEX;
        if ((depth || stencil) != ds_format)
            ok = false;
        else if (!ds_format && gl4a_format_is_integer(format) != !!(fmt->flags & GL4A_FMT_INTEGER))
            ok = false;
        else if (format == GL_DEPTH_COMPONENT && !depth)
            ok = false;
        else if (format == GL_DEPTH_STENCIL && (get ? !(depth && stencil) : !depth))
            ok = false;
        else if (format == GL_STENCIL_INDEX && (get ? !stencil : depth || !stencil))
            ok = false;
    }
    if (!ok)
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "%s: format %s and type %s do not fit %s", what,
                       gl4a_enum_str(format), gl4a_enum_str(type),
                       fmt ? gl4a_enum_str(fmt->gl) : "this operation");
    return ok;
}

/* GL 4.5 8.5 / table 8.17: 3D textures cannot hold depth or stencil, RGTC or ETC2/EAC
 * data (nor ASTC without the HDR or sliced 3D extension). */
static bool fits_3d(struct gl4a_context *ctx, GLenum target, GLenum ifmt,
                    const struct gl4a_format_info *fmt, const char *what)
{
    if (target != GL_TEXTURE_3D && target != GL_PROXY_TEXTURE_3D)
        return true;
    bool astc = ifmt >= 0x93B0 && ifmt <= 0x93DD;
    if ((fmt->flags & (GL4A_FMT_DEPTH | GL4A_FMT_STENCIL)) ||
        (ifmt >= GL_COMPRESSED_RED_RGTC1 && ifmt <= GL_COMPRESSED_SIGNED_RG_RGTC2) ||
        (ifmt >= GL_COMPRESSED_R11_EAC && ifmt <= GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC) ||
        (astc && !gl4a_has_es_ext("GL_KHR_texture_compression_astc_sliced_3d") &&
         !gl4a_has_es_ext("GL_KHR_texture_compression_astc_hdr"))) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "%s: %s in a 3D texture", what,
                       gl4a_enum_str(ifmt));
        return false;
    }
    return true;
}

static __thread struct gl4a_texture defaults[GL4A_NUM_TEX_SLOTS];

/* The texture bound to a unit and slot, the default texture's descriptor for name 0
 * (NULL if the default texture was never defined). */
struct gl4a_texture *gl4a_unit_texture(struct gl4a_context *ctx, GLuint unit, int slot)
{
    if (unit >= GL4A_MAX_TEX_UNITS || slot < 0 || slot >= GL4A_NUM_TEX_SLOTS)
        return NULL;
    GLuint name = ctx->tex_bindings[unit][slot];
    if (name)
        return gl4a_texture_get(name, false);
    return defaults[slot].fmt ? &defaults[slot] : NULL;
}

static struct gl4a_texture *bound_or_default(struct gl4a_context *ctx, GLenum target)
{
    int slot = gl4a_tex_slot(target);
    if (slot < 0)
        return NULL;
    GLuint name = ctx->tex_bindings[ctx->active_unit][slot];
    if (name)
        return gl4a_texture_get(name, true);
    struct gl4a_texture *t = &defaults[slot];
    if (!t->target) {
        t->target = is_cube_face(target) ? GL_TEXTURE_CUBE_MAP : target;
        t->es_target = gl4a_es_tex_target(t->target);
        t->kind = target == GL_TEXTURE_1D ? GL4A_TEX_1D_AS_2D
                  : target == GL_TEXTURE_1D_ARRAY ? GL4A_TEX_1D_ARRAY_AS_2D_ARRAY
                  : target == GL_TEXTURE_RECTANGLE ? GL4A_TEX_RECT_AS_2D : GL4A_TEX_NATIVE;
        t->max_level = 1000;
    }
    return t;
}

GLuint gl4a_tex_binding_es(struct gl4a_context *ctx, GLenum es_target)
{
    GLint v = 0;
    GLenum q = es_target == GL_TEXTURE_2D ? GL_TEXTURE_BINDING_2D
               : es_target == GL_TEXTURE_2D_ARRAY ? GL_TEXTURE_BINDING_2D_ARRAY
               : es_target == GL_TEXTURE_3D ? GL_TEXTURE_BINDING_3D
               : es_target == GL_TEXTURE_CUBE_MAP ? GL_TEXTURE_BINDING_CUBE_MAP
                                                  : GL_TEXTURE_BINDING_2D;
    gl4a_es.glGetIntegerv(q, &v);
    return (GLuint)v;
}

void GL4A_APIENTRY glActiveTexture(GLenum texture)
{
    GET_CTX();
    GLuint unit = texture - GL_TEXTURE0;
    if (unit >= (GLuint)gl4a_caps.max_combined_texture_units) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glActiveTexture(%s)", gl4a_enum_str(texture));
        return;
    }
    ctx->active_unit = unit;
    gl4a_es.glActiveTexture(texture);
}

static void init_new_texture(struct gl4a_texture *t, GLenum target)
{
    t->target = target;
    t->es_target = gl4a_es_tex_target(target);
    t->kind = target == GL_TEXTURE_1D ? GL4A_TEX_1D_AS_2D
              : target == GL_TEXTURE_1D_ARRAY ? GL4A_TEX_1D_ARRAY_AS_2D_ARRAY
              : target == GL_TEXTURE_RECTANGLE ? GL4A_TEX_RECT_AS_2D : GL4A_TEX_NATIVE;
}

void GL4A_APIENTRY glBindTexture(GLenum target, GLuint texture)
{
    GET_CTX();
    int slot = gl4a_tex_slot(target);
    if (slot < 0 || is_cube_face(target)) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glBindTexture(%s)", gl4a_enum_str(target));
        return;
    }
    bool fresh = false;
    if (texture) {
        struct gl4a_texture *t = gl4a_texture_get(texture, true);
        if (!t->target) {
            init_new_texture(t, target);
            fresh = true;
        } else if (t->target != target) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "texture %u is a %s, not %s", texture,
                           gl4a_enum_str(t->target), gl4a_enum_str(target));
            return;
        }
    }
    ctx->tex_bindings[ctx->active_unit][slot] = texture;
    GLenum es_target = gl4a_es_tex_target(target);
    gl4a_es.glBindTexture(es_target, texture);
    if (fresh && target == GL_TEXTURE_RECTANGLE) {
        /* Rectangle textures default to non-mipmapped filtering and clamping. */
        gl4a_es.glTexParameteri(es_target, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl4a_es.glTexParameteri(es_target, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl4a_es.glTexParameteri(es_target, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
}

void GL4A_APIENTRY glBindTextures(GLuint first, GLsizei count, const GLuint *textures)
{
    GET_CTX();
    GLuint saved = ctx->active_unit;
    for (GLsizei i = 0; i < count; i++) {
        GLuint unit = first + i;
        ctx->active_unit = unit;
        gl4a_es.glActiveTexture(GL_TEXTURE0 + unit);
        if (textures && textures[i]) {
            struct gl4a_texture *t = gl4a_texture_get(textures[i], false);
            if (!t || !t->target) {
                gl4a_set_error(ctx, GL_INVALID_OPERATION, "glBindTextures: %u has no target",
                               textures[i]);
                continue;
            }
            glBindTexture(t->target, textures[i]);
        } else {
            for (int s = 0; s < GL4A_NUM_TEX_SLOTS; s++) {
                static const GLenum slot_targets[GL4A_NUM_TEX_SLOTS] = {
                    GL_TEXTURE_1D, GL_TEXTURE_2D, GL_TEXTURE_3D, GL_TEXTURE_1D_ARRAY,
                    GL_TEXTURE_2D_ARRAY, GL_TEXTURE_RECTANGLE, GL_TEXTURE_CUBE_MAP,
                    GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_BUFFER, GL_TEXTURE_2D_MULTISAMPLE,
                    GL_TEXTURE_2D_MULTISAMPLE_ARRAY };
                if (ctx->tex_bindings[unit][s])
                    glBindTexture(slot_targets[s], 0);
            }
        }
    }
    ctx->active_unit = saved;
    gl4a_es.glActiveTexture(GL_TEXTURE0 + saved);
}

void GL4A_APIENTRY glDeleteTextures(GLsizei n, const GLuint *textures)
{
    GET_CTX();
    for (GLsizei i = 0; i < n; i++) {
        GLuint name = textures[i];
        if (!name)
            continue;
        for (int u = 0; u < GL4A_MAX_TEX_UNITS; u++)
            for (int s = 0; s < GL4A_NUM_TEX_SLOTS; s++)
                if (ctx->tex_bindings[u][s] == name)
                    ctx->tex_bindings[u][s] = 0;
        /* the driver unbinds it everywhere; keep the tracked image state in step */
        for (int u = 0; u < GL4A_MAX_IMAGE_UNITS; u++)
            if (ctx->image_units[u].texture == name)
                ctx->image_units[u].texture = 0;
        for (int k = 0; k < GL4A_IMG_TEX_UNITS; k++)
            if (ctx->img_tex[k] == name)
                ctx->img_tex[k] = 0;
        pthread_mutex_lock(&gl4a_objs.lock);
        struct gl4a_texture *t = gl4a_map_remove(&gl4a_objs.textures, name);
        pthread_mutex_unlock(&gl4a_objs.lock);
        if (t && t->buffer)
            gl4a_tbo_forget(name);
        free(t);
    }
    gl4a_es.glDeleteTextures(n, textures);
}

/* ------------------------------------------------------------ pixel store */

static void pixel_store(struct gl4a_context *ctx, GLenum pname, GLint v)
{
    switch (pname) {
    case GL_PACK_SWAP_BYTES: ctx->pack.swap_bytes = v; return;
    case GL_PACK_LSB_FIRST: ctx->pack.lsb_first = v; return;
    case GL_UNPACK_SWAP_BYTES: ctx->unpack.swap_bytes = v; return;
    case GL_UNPACK_LSB_FIRST: ctx->unpack.lsb_first = v; return;
    case GL_PACK_IMAGE_HEIGHT: ctx->pack.image_height = v; return;
    case GL_PACK_SKIP_IMAGES: ctx->pack.skip_images = v; return;
    case GL_PACK_ROW_LENGTH: ctx->pack.row_length = v; break;
    case GL_PACK_SKIP_ROWS: ctx->pack.skip_rows = v; break;
    case GL_PACK_SKIP_PIXELS: ctx->pack.skip_pixels = v; break;
    case GL_PACK_ALIGNMENT: ctx->pack.alignment = v; break;
    case GL_UNPACK_ROW_LENGTH: ctx->unpack.row_length = v; break;
    case GL_UNPACK_IMAGE_HEIGHT: ctx->unpack.image_height = v; break;
    case GL_UNPACK_SKIP_ROWS: ctx->unpack.skip_rows = v; break;
    case GL_UNPACK_SKIP_PIXELS: ctx->unpack.skip_pixels = v; break;
    case GL_UNPACK_SKIP_IMAGES: ctx->unpack.skip_images = v; break;
    case GL_UNPACK_ALIGNMENT: ctx->unpack.alignment = v; break;
    /* ES has no compressed block pixel storage: GL4ALL applies it (compressed_image) */
    case GL_UNPACK_COMPRESSED_BLOCK_WIDTH: ctx->unpack.block_w = v; return;
    case GL_UNPACK_COMPRESSED_BLOCK_HEIGHT: ctx->unpack.block_h = v; return;
    case GL_UNPACK_COMPRESSED_BLOCK_DEPTH: ctx->unpack.block_d = v; return;
    case GL_UNPACK_COMPRESSED_BLOCK_SIZE: ctx->unpack.block_size = v; return;
    case GL_PACK_COMPRESSED_BLOCK_WIDTH: ctx->pack.block_w = v; return;
    case GL_PACK_COMPRESSED_BLOCK_HEIGHT: ctx->pack.block_h = v; return;
    case GL_PACK_COMPRESSED_BLOCK_DEPTH: ctx->pack.block_d = v; return;
    case GL_PACK_COMPRESSED_BLOCK_SIZE: ctx->pack.block_size = v; return;
    default:
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glPixelStore(%s)", gl4a_enum_str(pname));
        return;
    }
    gl4a_es.glPixelStorei(pname, v);
}

void GL4A_APIENTRY glPixelStorei(GLenum pname, GLint param)
{
    GET_CTX();
    pixel_store(ctx, pname, param);
}

void GL4A_APIENTRY glPixelStoref(GLenum pname, GLfloat param)
{
    GET_CTX();
    pixel_store(ctx, pname, (GLint)param);
}

static struct gl4a_pixel_store store_of(const struct gl4a_context *ctx, bool pack)
{
    struct gl4a_pixel_store ps;
    const __typeof__(ctx->pack) *p = pack ? &ctx->pack : &ctx->unpack;
    ps.row_length = p->row_length;
    ps.image_height = p->image_height;
    ps.skip_rows = p->skip_rows;
    ps.skip_pixels = p->skip_pixels;
    ps.skip_images = p->skip_images;
    ps.alignment = p->alignment;
    ps.swap_bytes = p->swap_bytes;
    ps.lsb_first = p->lsb_first;
    return ps;
}

/* Puts ES unpack state into "tightly packed client memory" mode. */
static void es_unpack_reset(struct gl4a_context *ctx)
{
    if (ctx->pixel_unpack_buffer)
        gl4a_es.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    gl4a_es.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl4a_es.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    gl4a_es.glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 0);
    gl4a_es.glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    gl4a_es.glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    gl4a_es.glPixelStorei(GL_UNPACK_SKIP_IMAGES, 0);
}

static void es_unpack_restore(struct gl4a_context *ctx)
{
    if (ctx->pixel_unpack_buffer)
        gl4a_es.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, ctx->pixel_unpack_buffer);
    gl4a_es.glPixelStorei(GL_UNPACK_ALIGNMENT, ctx->unpack.alignment);
    gl4a_es.glPixelStorei(GL_UNPACK_ROW_LENGTH, ctx->unpack.row_length);
    gl4a_es.glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, ctx->unpack.image_height);
    gl4a_es.glPixelStorei(GL_UNPACK_SKIP_ROWS, ctx->unpack.skip_rows);
    gl4a_es.glPixelStorei(GL_UNPACK_SKIP_PIXELS, ctx->unpack.skip_pixels);
    gl4a_es.glPixelStorei(GL_UNPACK_SKIP_IMAGES, ctx->unpack.skip_images);
}

/* Resolves client pixel data (handles pixel unpack buffers). *mapped is set when
 * the caller must unmap the unpack buffer afterwards. */
static const void *client_pixels(struct gl4a_context *ctx, const void *pixels, size_t size,
                                 bool *mapped)
{
    *mapped = false;
    if (!ctx->pixel_unpack_buffer)
        return pixels;
    const uint8_t *p = gl4a_map_buffer_for_read(ctx, GL_PIXEL_UNPACK_BUFFER,
                                                (GLintptr)pixels, (GLsizeiptr)size);
    *mapped = p != NULL;
    return p;
}

/* ------------------------------------------------------------ uploads */

enum es_call { ES_IMAGE, ES_SUBIMAGE };

static bool target_is_3d(GLenum es_target)
{
    return es_target == GL_TEXTURE_3D || es_target == GL_TEXTURE_2D_ARRAY ||
           es_target == GL_TEXTURE_CUBE_MAP_ARRAY;
}

/* ------------------------------------------------------------ driver-only immutability
 * ES images need immutable storage, desktop GL only a texture. A mutable texture bound
 * to an image unit gets that storage in the driver and stays mutable for the application:
 * later glTexImage calls of the same shape update it, others start over. */

static GLint minified(GLint size, GLint level)
{
    GLint v = size >> level;
    return v > 0 ? v : 1;
}

static bool es_storage_holds(const struct gl4a_texture *t, const struct gl4a_format_info *fmt,
                             GLint level, GLsizei w, GLsizei h, GLsizei d)
{
    if (!t->fmt || fmt->es != t->fmt->es || level < 0 || level >= t->es_levels)
        return false;
    bool array_h = t->kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY;
    bool minify_d = t->es_target == GL_TEXTURE_3D;
    return w == minified(t->width, level) &&
           h == (array_h ? t->height : minified(t->height, level)) &&
           d == (minify_d ? minified(t->depth, level) : t->depth);
}

/* The texture must be bound to its target. */
static void drop_es_storage(struct gl4a_texture *t)
{
    static const GLenum ints[] = {
        GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER, GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T,
        GL_TEXTURE_WRAP_R, GL_TEXTURE_BASE_LEVEL, GL_TEXTURE_MAX_LEVEL, GL_TEXTURE_COMPARE_MODE,
        GL_TEXTURE_COMPARE_FUNC, GL_TEXTURE_SWIZZLE_R, GL_TEXTURE_SWIZZLE_G, GL_TEXTURE_SWIZZLE_B,
        GL_TEXTURE_SWIZZLE_A,
    };
    enum { N = sizeof(ints) / sizeof(ints[0]) };
    GLint v[N];
    GLfloat lod[2];
    for (int i = 0; i < N; i++)
        gl4a_es.glGetTexParameteriv(t->es_target, ints[i], &v[i]);
    gl4a_es.glGetTexParameterfv(t->es_target, GL_TEXTURE_MIN_LOD, &lod[0]);
    gl4a_es.glGetTexParameterfv(t->es_target, GL_TEXTURE_MAX_LOD, &lod[1]);
    GLuint name = t->name;
    gl4a_es.glDeleteTextures(1, &name);
    gl4a_es.glBindTexture(t->es_target, name);
    for (int i = 0; i < N; i++)
        gl4a_es.glTexParameteri(t->es_target, ints[i], v[i]);
    gl4a_es.glTexParameterf(t->es_target, GL_TEXTURE_MIN_LOD, lod[0]);
    gl4a_es.glTexParameterf(t->es_target, GL_TEXTURE_MAX_LOD, lod[1]);
    t->es_immutable = false;
    t->es_levels = 0;
}

static void es_storage_alloc(GLenum target, GLint levels, GLenum ifmt, GLint w, GLint h, GLint d)
{
    if (target == GL_TEXTURE_2D_ARRAY || target == GL_TEXTURE_3D ||
        target == GL_TEXTURE_CUBE_MAP_ARRAY)
        gl4a_es.glTexStorage3D(target, levels, ifmt, w, h, d);
    else
        gl4a_es.glTexStorage2D(target, levels, ifmt, w, h);
}

/* Gives a mutable texture immutable driver storage, keeping its contents. */
static void make_es_immutable(struct gl4a_context *ctx, struct gl4a_texture *t)
{
    if (!t || t->immutable || t->es_immutable || !t->fmt || t->es_target == GL_TEXTURE_BUFFER ||
        !t->es_target || !gl4a_es.glCopyImageSubData ||
        (t->fmt->flags & (GL4A_FMT_CPU_DECODE | GL4A_FMT_NATIVE_COMPRESSED)))
        return;
    GLenum target = t->es_target;
    GLenum face = target == GL_TEXTURE_CUBE_MAP ? GL_TEXTURE_CUBE_MAP_POSITIVE_X : target;
    GLuint saved = gl4a_tex_binding_es(ctx, target);
    gl4a_es.glBindTexture(target, t->name);
    GLint w = 0, h = 0, d = 0;
    gl4a_es.glGetTexLevelParameteriv(face, 0, GL_TEXTURE_WIDTH, &w);
    gl4a_es.glGetTexLevelParameteriv(face, 0, GL_TEXTURE_HEIGHT, &h);
    gl4a_es.glGetTexLevelParameteriv(face, 0, GL_TEXTURE_DEPTH, &d);
    if (w <= 0 || h <= 0 || d <= 0) {
        gl4a_es.glBindTexture(target, saved);
        return; /* no level 0: nothing to give storage to yet */
    }
    GLint size = w > h ? w : h;
    if (target == GL_TEXTURE_3D && d > size)
        size = d;
    GLint levels = 1;
    while (size >> levels)
        levels++;

    /* Copies need a complete texture, which a lone level 0 is not by default. */
    GLint min_filter = GL_NEAREST;
    gl4a_es.glGetTexParameteriv(target, GL_TEXTURE_MIN_FILTER, &min_filter);
    gl4a_es.glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);

    GLuint tmp;
    gl4a_es.glGenTextures(1, &tmp);
    gl4a_es.glBindTexture(target, tmp);
    es_storage_alloc(target, levels, t->fmt->es, w, h, d);
    gl4a_es.glTexParameteri(target, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    bool defined[32] = { false };
    for (GLint l = 0; l < levels; l++) {
        GLint lw = 0, lh = 0, ld = 0;
        gl4a_es.glBindTexture(target, t->name);
        gl4a_es.glGetTexLevelParameteriv(face, l, GL_TEXTURE_WIDTH, &lw);
        gl4a_es.glGetTexLevelParameteriv(face, l, GL_TEXTURE_HEIGHT, &lh);
        gl4a_es.glGetTexLevelParameteriv(face, l, GL_TEXTURE_DEPTH, &ld);
        GLint ed = target == GL_TEXTURE_3D ? minified(d, l) : d;
        if (lw != minified(w, l) || lh != minified(h, l) || ld != ed)
            continue;
        defined[l] = true;
        gl4a_es.glCopyImageSubData(t->name, target, l, 0, 0, 0, tmp, target, l, 0, 0, 0, lw, lh,
                                   target == GL_TEXTURE_CUBE_MAP ? 6 : ed);
    }
    gl4a_es.glBindTexture(target, t->name);
    es_storage_alloc(target, levels, t->fmt->es, w, h, d);
    for (GLint l = 0; l < levels; l++) {
        if (!defined[l])
            continue;
        GLint ed = target == GL_TEXTURE_3D ? minified(d, l) : d;
        gl4a_es.glCopyImageSubData(tmp, target, l, 0, 0, 0, t->name, target, l, 0, 0, 0,
                                   minified(w, l), minified(h, l),
                                   target == GL_TEXTURE_CUBE_MAP ? 6 : ed);
    }
    gl4a_es.glDeleteTextures(1, &tmp);
    gl4a_es.glTexParameteri(target, GL_TEXTURE_MIN_FILTER, min_filter);
    gl4a_es.glBindTexture(target, saved);
    t->es_immutable = true;
    t->es_levels = levels;
}

/* Issues the ES upload for desktop coordinates, remapping 1D/1D-array textures. */
static void es_tex_call(struct gl4a_texture *t, GLenum target, enum es_call call, GLint level,
                        GLenum es_ifmt, GLint x, GLint y, GLint z, GLsizei w, GLsizei h,
                        GLsizei d, GLenum format, GLenum type, const void *data)
{
    GLenum es_target = is_cube_face(target) ? target : gl4a_es_tex_target(target);
    enum gl4a_tex_kind kind = t ? t->kind : GL4A_TEX_NATIVE;
    if (kind == GL4A_TEX_1D_AS_2D) {
        y = 0;
        h = 1;
    } else if (kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY) {
        /* desktop (x, layer) / (w, layers) -> ES (x, 0, layer) / (w, 1, layers) */
        z = y;
        d = h;
        y = 0;
        h = 1;
    }
    bool is3d = es_target == GL_TEXTURE_3D || es_target == GL_TEXTURE_2D_ARRAY ||
                es_target == GL_TEXTURE_CUBE_MAP_ARRAY;
    if (call == ES_IMAGE) {
        if (is3d)
            gl4a_es.glTexImage3D(es_target, level, es_ifmt, w, h, d, 0, format, type, data);
        else
            gl4a_es.glTexImage2D(es_target, level, es_ifmt, w, h, 0, format, type, data);
    } else {
        if (is3d)
            gl4a_es.glTexSubImage3D(es_target, level, x, y, z, w, h, d, format, type, data);
        else
            gl4a_es.glTexSubImage2D(es_target, level, x, y, w, h, format, type, data);
    }
}

/* Compatibility-profile alpha, luminance, luminance-alpha and intensity formats are
 * stored in one or two channels (formats.c) read through a swizzle. */
static bool legacy_format(const struct gl4a_format_info *fmt)
{
    return fmt && (fmt->base == GL_ALPHA || fmt->base == GL_LUMINANCE ||
                   fmt->base == GL_LUMINANCE_ALPHA || fmt->base == GL_INTENSITY);
}

/* R16F stored as RGBA16F (formats.c): rendering and image stores may leave other
 * values in green, blue and alpha */
static bool red_in_rgba(const struct gl4a_format_info *fmt)
{
    return fmt && fmt->gl == GL_R16F && fmt->es == GL_RGBA16F;
}

static void legacy_swizzle(struct gl4a_texture *t)
{
    if (!t->es_target)
        return;
    GLint s[4];
    if (red_in_rgba(t->fmt)) {
        t->legacy_swizzle = true;
        gl4a_es.glTexParameteri(t->es_target, GL_TEXTURE_SWIZZLE_R, GL_RED);
        gl4a_es.glTexParameteri(t->es_target, GL_TEXTURE_SWIZZLE_G, GL_ZERO);
        gl4a_es.glTexParameteri(t->es_target, GL_TEXTURE_SWIZZLE_B, GL_ZERO);
        gl4a_es.glTexParameteri(t->es_target, GL_TEXTURE_SWIZZLE_A, GL_ONE);
        return;
    }
    if (!legacy_format(t->fmt)) {
        if (!t->legacy_swizzle)
            return;
        /* redefined with an ordinary format: back to the identity */
        t->legacy_swizzle = false;
        gl4a_es.glTexParameteri(t->es_target, GL_TEXTURE_SWIZZLE_R, GL_RED);
        gl4a_es.glTexParameteri(t->es_target, GL_TEXTURE_SWIZZLE_G, GL_GREEN);
        gl4a_es.glTexParameteri(t->es_target, GL_TEXTURE_SWIZZLE_B, GL_BLUE);
        gl4a_es.glTexParameteri(t->es_target, GL_TEXTURE_SWIZZLE_A, GL_ALPHA);
        return;
    }
    t->legacy_swizzle = true;
    switch (t->fmt->base) {
    case GL_ALPHA: s[0] = s[1] = s[2] = GL_ZERO, s[3] = GL_RED; break;
    case GL_LUMINANCE: s[0] = s[1] = s[2] = GL_RED, s[3] = GL_ONE; break;
    case GL_LUMINANCE_ALPHA: s[0] = s[1] = s[2] = GL_RED, s[3] = GL_GREEN; break;
    default: s[0] = s[1] = s[2] = s[3] = GL_RED; break;
    }
    gl4a_es.glTexParameteri(t->es_target, GL_TEXTURE_SWIZZLE_R, s[0]);
    gl4a_es.glTexParameteri(t->es_target, GL_TEXTURE_SWIZZLE_G, s[1]);
    gl4a_es.glTexParameteri(t->es_target, GL_TEXTURE_SWIZZLE_B, s[2]);
    gl4a_es.glTexParameteri(t->es_target, GL_TEXTURE_SWIZZLE_A, s[3]);
}

static void tex_image(struct gl4a_context *ctx, GLenum target, enum es_call call, GLint level,
                      GLenum internalformat, GLint x, GLint y, GLint z, GLsizei w, GLsizei h,
                      GLsizei d, GLenum format, GLenum type, const void *pixels)
{
    struct gl4a_texture *t = bound_or_default(ctx, target);
    if (!t) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "texture target %s", gl4a_enum_str(target));
        return;
    }
    if (gl4a_buffer_shadow_mapped(ctx->pixel_unpack_buffer)) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "pixel unpack buffer is mapped");
        return;
    }
    GL4A_TRACE("tex%s %u %s level %d ifmt %s at %d,%d,%d size %dx%dx%d %s/%s row %d align %d "
               "skip %d,%d pbo %u", call == ES_IMAGE ? "image" : "subimage", t->name,
               gl4a_enum_str(target), level, gl4a_enum_str(internalformat), x, y, z, w, h, d,
               gl4a_enum_str(format), gl4a_enum_str(type), ctx->unpack.row_length,
               ctx->unpack.alignment, ctx->unpack.skip_pixels, ctx->unpack.skip_rows,
               ctx->pixel_unpack_buffer);
    const struct gl4a_format_info *fmt;
    if (call == ES_IMAGE) {
        fmt = gl4a_format_resolve(internalformat, format, type);
        if (!fmt) {
            gl4a_set_error(ctx, GL_INVALID_VALUE, "unsupported internal format %s",
                           gl4a_enum_str(internalformat));
            return;
        }
        if (t->immutable) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "glTexImage on immutable texture");
            return;
        }
        if (!transfer_valid(ctx, fmt, format, type, false, "glTexImage") ||
            !fits_3d(ctx, target, internalformat, fmt, "glTexImage3D"))
            return;
        bool into_storage = false;
        if (t->es_immutable) {
            into_storage = es_storage_holds(t, fmt, level, w, h, d);
            if (!into_storage)
                drop_es_storage(t);
        }
        if (level == 0 || !t->fmt) {
            t->fmt = fmt;
            t->internalformat = internalformat;
            t->width = w;
            t->height = h;
            t->depth = d;
            legacy_swizzle(t);
        }
        if (into_storage) {
            if (!pixels && !ctx->pixel_unpack_buffer)
                return;
            call = ES_SUBIMAGE;
        }
    } else {
        fmt = t->fmt;
        if (!fmt) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "glTexSubImage on undefined texture");
            return;
        }
        if (!transfer_valid(ctx, fmt, format, type, false, "glTexSubImage"))
            return;
    }
    /* GL4A_FMT_CPU_DECODE storage is uncompressed: plain pixels just upload as usual */
    bool plain_into_decoded = (fmt->flags & GL4A_FMT_CPU_DECODE) &&
                              (pixels || ctx->pixel_unpack_buffer);
    if (!plain_into_decoded && (fmt->flags & (GL4A_FMT_CPU_DECODE | GL4A_FMT_NATIVE_COMPRESSED))) {
        if (pixels || ctx->pixel_unpack_buffer) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION,
                           "uncompressed upload into compressed format %s",
                           gl4a_enum_str(fmt->gl));
            return;
        }
        if (fmt->flags & GL4A_FMT_NATIVE_COMPRESSED) {
            /* Allocate native compressed storage with an empty compressed image. */
            size_t sz = gl4a_compressed_size(fmt, w, h, d);
            void *zero = calloc(1, sz ? sz : 1);
            GLenum es_target = is_cube_face(target) ? target : gl4a_es_tex_target(target);
            if (es_target == GL_TEXTURE_2D_ARRAY || es_target == GL_TEXTURE_3D)
                gl4a_es.glCompressedTexImage3D(es_target, level, fmt->es, w, h, d, 0,
                                               (GLsizei)sz, zero);
            else
                gl4a_es.glCompressedTexImage2D(es_target, level, fmt->es, w, h, 0,
                                               (GLsizei)sz, zero);
            free(zero);
            return;
        }
        es_tex_call(t, target, call, level, fmt->es, x, y, z, w, h, d, fmt->format, fmt->type,
                    NULL);
        return;
    }

    bool no_data = !pixels && !ctx->pixel_unpack_buffer;
    if (no_data) {
        es_tex_call(t, target, call, level, fmt->es, x, y, z, w, h, d, fmt->format, fmt->type,
                    NULL);
        return;
    }
    if (legacy_format(fmt)) {
        /* pixels as RGBA, then the alpha / luminance (red) / intensity channels */
        bool natural = type == GL_UNSIGNED_BYTE && !ctx->unpack.swap_bytes &&
                       (format == fmt->base || (fmt->base == GL_INTENSITY &&
                                                (format == GL_LUMINANCE || format == GL_RED)));
        if (natural && t->kind != GL4A_TEX_1D_ARRAY_AS_2D_ARRAY) {
            es_tex_call(t, target, call, level, fmt->es, x, y, z, w, h, d, fmt->format,
                        GL_UNSIGNED_BYTE, pixels);
            return;
        }
        struct gl4a_pixel_store ps = store_of(ctx, false);
        if (!target_is_3d(t->es_target)) {
            ps.image_height = 0;
            ps.skip_images = 0;
        }
        size_t row, image, total;
        size_t off = gl4a_image_layout(&ps, format, type, w, h, d, &row, &image, &total);
        if (!gl4a_pixel_bytes(format, type)) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "invalid format/type %s/%s",
                           gl4a_enum_str(format), gl4a_enum_str(type));
            return;
        }
        bool mapped;
        const uint8_t *src = client_pixels(ctx, pixels, total, &mapped);
        if (!src) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "cannot access pixel unpack buffer");
            return;
        }
        size_t n = (size_t)w * h * d;
        int nc = fmt->format == GL_RG ? 2 : 1;
        uint8_t *rgba = gl4a_scratch(ctx, n * (4 + nc) + 1);
        uint8_t *out = rgba + n * 4;
        struct gl4a_image si = { (void *)(src + off), format, type, row, image, ps.swap_bytes };
        struct gl4a_image di = { rgba, GL_RGBA, GL_UNSIGNED_BYTE, (size_t)w * 4,
                                 (size_t)w * h * 4, false };
        bool ok = gl4a_convert_image(&si, &di, w, h, d);
        if (mapped)
            gl4a_unmap_buffer_internal(ctx, GL_PIXEL_UNPACK_BUFFER);
        if (!ok) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "cannot convert %s/%s to %s",
                           gl4a_enum_str(format), gl4a_enum_str(type), gl4a_enum_str(fmt->gl));
            return;
        }
        for (size_t i = 0; i < n; i++) {
            if (fmt->base == GL_ALPHA) {
                out[i] = rgba[4 * i + 3];
            } else if (nc == 2) {
                out[2 * i] = rgba[4 * i];
                out[2 * i + 1] = rgba[4 * i + 3];
            } else {
                out[i] = rgba[4 * i];
            }
        }
        es_unpack_reset(ctx);
        es_tex_call(t, target, call, level, fmt->es, x, y, z, w, h, d, fmt->format,
                    GL_UNSIGNED_BYTE, out);
        es_unpack_restore(ctx);
        return;
    }
    if (gl4a_format_es_accepts(fmt, format, type) && !ctx->unpack.swap_bytes) {
        if (t->kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY &&
            (ctx->unpack.skip_rows || ctx->unpack.image_height || ctx->unpack.skip_images)) {
            /* Rows of the desktop image become images of the ES array. */
            gl4a_es.glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, 1);
            gl4a_es.glPixelStorei(GL_UNPACK_SKIP_IMAGES, ctx->unpack.skip_rows);
            gl4a_es.glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
            es_tex_call(t, target, call, level, fmt->es, x, y, z, w, h, d, format, type, pixels);
            es_unpack_restore(ctx);
        } else {
            es_tex_call(t, target, call, level, fmt->es, x, y, z, w, h, d, format, type, pixels);
        }
        return;
    }

    /* Convert on the CPU into the canonical ES format/type. */
    struct gl4a_pixel_store ps = store_of(ctx, false);
    if (!target_is_3d(t->es_target)) {
        ps.image_height = 0;
        ps.skip_images = 0; /* only 3D images use them */
    }
    size_t row, image, total;
    size_t off = gl4a_image_layout(&ps, format, type, w, h, d, &row, &image, &total);
    int dst_bpp = gl4a_pixel_bytes(fmt->format, fmt->type);
    if (!gl4a_pixel_bytes(format, type) || !dst_bpp) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "invalid format/type %s/%s",
                       gl4a_enum_str(format), gl4a_enum_str(type));
        return;
    }
    bool mapped;
    const uint8_t *src = client_pixels(ctx, pixels, total, &mapped);
    if (!src) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "cannot access pixel unpack buffer");
        return;
    }
    size_t dst_size = (size_t)w * h * d * dst_bpp;
    void *dst = gl4a_scratch(ctx, dst_size ? dst_size : 1);
    struct gl4a_image si = { (void *)(src + off), format, type, row, image, ps.swap_bytes };
    struct gl4a_image di = { dst, fmt->format, fmt->type, (size_t)w * dst_bpp,
                             (size_t)w * h * dst_bpp, false };
    bool ok = gl4a_convert_image(&si, &di, w, h, d);
    if (mapped)
        gl4a_unmap_buffer_internal(ctx, GL_PIXEL_UNPACK_BUFFER);
    if (!ok) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "cannot convert %s/%s to %s",
                       gl4a_enum_str(format), gl4a_enum_str(type), gl4a_enum_str(fmt->gl));
        return;
    }
    es_unpack_reset(ctx);
    es_tex_call(t, target, call, level, fmt->es, x, y, z, w, h, d, fmt->format, fmt->type, dst);
    es_unpack_restore(ctx);
}

/* ------------------------------------------------------------ proxies */

static __thread struct { GLenum target; GLsizei w, h, d; GLenum ifmt; } proxies[10];

static void proxy_image(struct gl4a_context *ctx, GLenum target, GLint level, GLenum ifmt,
                        GLsizei w, GLsizei h, GLsizei d)
{
    int i = 0;
    for (; i < 9 && proxies[i].target && proxies[i].target != target; i++)
        ;
    proxies[i].target = target;
    GLint max = gl4a_caps.max_texture_size >> (level > 0 ? level : 0);
    bool ok = gl4a_format_resolve(ifmt, GL_RGBA, GL_UNSIGNED_BYTE) && w <= max && h <= max &&
              d <= max && w >= 0 && h >= 0 && d >= 0;
    proxies[i].w = ok ? w : 0;
    proxies[i].h = ok ? h : 0;
    proxies[i].d = ok ? d : 0;
    proxies[i].ifmt = ok ? ifmt : 0;
}

/* ------------------------------------------------------------ glTexImage* */

void GL4A_APIENTRY glTexImage1D(GLenum target, GLint level, GLint internalformat, GLsizei width,
                                GLint border, GLenum format, GLenum type, const void *pixels)
{
    GET_CTX();
    if (target == GL_PROXY_TEXTURE_1D) {
        proxy_image(ctx, target, level, internalformat, width, 1, 1);
        return;
    }
    if (target != GL_TEXTURE_1D) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glTexImage1D(%s)", gl4a_enum_str(target));
        return;
    }
    tex_image(ctx, target, ES_IMAGE, level, internalformat, 0, 0, 0, width, 1, 1, format, type,
              pixels);
}

void GL4A_APIENTRY glTexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width,
                                GLsizei height, GLint border, GLenum format, GLenum type,
                                const void *pixels)
{
    GET_CTX();
    if (is_proxy(target)) {
        proxy_image(ctx, target, level, internalformat, width, height, 1);
        return;
    }
    if (target == GL_TEXTURE_1D_ARRAY) {
        tex_image(ctx, target, ES_IMAGE, level, internalformat, 0, 0, 0, width, height, 1,
                  format, type, pixels);
        return;
    }
    tex_image(ctx, target, ES_IMAGE, level, internalformat, 0, 0, 0, width, height, 1, format,
              type, pixels);
}

void GL4A_APIENTRY glTexImage3D(GLenum target, GLint level, GLint internalformat, GLsizei width,
                                GLsizei height, GLsizei depth, GLint border, GLenum format,
                                GLenum type, const void *pixels)
{
    GET_CTX();
    if (is_proxy(target)) {
        proxy_image(ctx, target, level, internalformat, width, height, depth);
        return;
    }
    tex_image(ctx, target, ES_IMAGE, level, internalformat, 0, 0, 0, width, height, depth,
              format, type, pixels);
}

void GL4A_APIENTRY glTexSubImage1D(GLenum target, GLint level, GLint xoffset, GLsizei width,
                                   GLenum format, GLenum type, const void *pixels)
{
    GET_CTX();
    tex_image(ctx, target, ES_SUBIMAGE, level, 0, xoffset, 0, 0, width, 1, 1, format, type,
              pixels);
}

void GL4A_APIENTRY glTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset,
                                   GLsizei width, GLsizei height, GLenum format, GLenum type,
                                   const void *pixels)
{
    GET_CTX();
    tex_image(ctx, target, ES_SUBIMAGE, level, 0, xoffset, yoffset, 0, width, height, 1, format,
              type, pixels);
}

void GL4A_APIENTRY glTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset,
                                   GLint zoffset, GLsizei width, GLsizei height, GLsizei depth,
                                   GLenum format, GLenum type, const void *pixels)
{
    GET_CTX();
    tex_image(ctx, target, ES_SUBIMAGE, level, 0, xoffset, yoffset, zoffset, width, height,
              depth, format, type, pixels);
}

/* ------------------------------------------------------------ storage */

static void tex_storage(struct gl4a_context *ctx, GLenum target, GLsizei levels, GLenum ifmt,
                        GLsizei w, GLsizei h, GLsizei d)
{
    if (is_proxy(target)) {
        proxy_image(ctx, target, 0, ifmt, w, h, d);
        return;
    }
    struct gl4a_texture *t = bound_or_default(ctx, target);
    const struct gl4a_format_info *fmt = gl4a_format_lookup(ifmt);
    GL4A_TRACE("texstorage %u %s levels %d %s %dx%dx%d", t ? t->name : 0, gl4a_enum_str(target),
               levels, gl4a_enum_str(ifmt), w, h, d);
    if (!t || !fmt) {
        gl4a_set_error(ctx, t ? GL_INVALID_ENUM : GL_INVALID_OPERATION,
                       "glTexStorage(%s, %s)", gl4a_enum_str(target), gl4a_enum_str(ifmt));
        return;
    }
    if (t->immutable) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glTexStorage on immutable texture");
        return;
    }
    if (!fits_3d(ctx, target, ifmt, fmt, "glTexStorage3D"))
        return;
    if (t->es_immutable)
        drop_es_storage(t);
    t->fmt = fmt;
    t->internalformat = ifmt;
    t->width = w;
    t->height = h;
    t->depth = d;
    t->immutable = true;
    t->immutable_levels = levels;
    legacy_swizzle(t);
    GLenum es_target = gl4a_es_tex_target(target);
    switch (t->kind) {
    case GL4A_TEX_1D_AS_2D:
        gl4a_es.glTexStorage2D(es_target, levels, fmt->es, w, 1);
        return;
    case GL4A_TEX_1D_ARRAY_AS_2D_ARRAY:
        gl4a_es.glTexStorage3D(es_target, levels, fmt->es, w, 1, h);
        return;
    default:
        break;
    }
    if (es_target == GL_TEXTURE_3D || es_target == GL_TEXTURE_2D_ARRAY ||
        es_target == GL_TEXTURE_CUBE_MAP_ARRAY)
        gl4a_es.glTexStorage3D(es_target, levels, fmt->es, w, h, d);
    else
        gl4a_es.glTexStorage2D(es_target, levels, fmt->es, w, h);
}

void GL4A_APIENTRY glTexStorage1D(GLenum target, GLsizei levels, GLenum internalformat,
                                  GLsizei width)
{
    GET_CTX();
    tex_storage(ctx, target, levels, internalformat, width, 1, 1);
}

void GL4A_APIENTRY glTexStorage2D(GLenum target, GLsizei levels, GLenum internalformat,
                                  GLsizei width, GLsizei height)
{
    GET_CTX();
    tex_storage(ctx, target, levels, internalformat, width, height, 1);
}

void GL4A_APIENTRY glTexStorage3D(GLenum target, GLsizei levels, GLenum internalformat,
                                  GLsizei width, GLsizei height, GLsizei depth)
{
    GET_CTX();
    tex_storage(ctx, target, levels, internalformat, width, height, depth);
}

static GLenum renderable_ms_format(GLenum ifmt)
{
    const struct gl4a_format_info *fmt = gl4a_format_lookup(ifmt);
    return fmt ? fmt->es : ifmt;
}

void GL4A_APIENTRY glTexStorage2DMultisample(GLenum target, GLsizei samples,
                                             GLenum internalformat, GLsizei width,
                                             GLsizei height, GLboolean fixedsamplelocations)
{
    GET_CTX();
    struct gl4a_texture *t = bound_or_default(ctx, target);
    if (t && t->name) {
        t->internalformat = internalformat;
        t->fmt = gl4a_format_lookup(internalformat);
        t->width = width;
        t->height = height;
        t->depth = 1;
        t->immutable = true;
    }
    gl4a_es.glTexStorage2DMultisample(target, samples, renderable_ms_format(internalformat),
                                      width, height, fixedsamplelocations);
    if (t && t->name) /* the driver may round the count up */
        gl4a_es.glGetTexLevelParameteriv(target, 0, GL_TEXTURE_SAMPLES, &t->samples);
}

void GL4A_APIENTRY glTexStorage3DMultisample(GLenum target, GLsizei samples,
                                             GLenum internalformat, GLsizei width,
                                             GLsizei height, GLsizei depth,
                                             GLboolean fixedsamplelocations)
{
    GET_CTX();
    if (!gl4a_es.glTexStorage3DMultisample) {
        gl4a_missing_es("glTexStorage3DMultisample");
        return;
    }
    struct gl4a_texture *t = bound_or_default(ctx, target);
    if (t && t->name) {
        t->internalformat = internalformat;
        t->fmt = gl4a_format_lookup(internalformat);
        t->width = width;
        t->height = height;
        t->depth = depth;
        t->immutable = true;
    }
    gl4a_es.glTexStorage3DMultisample(target, samples, renderable_ms_format(internalformat),
                                      width, height, depth, fixedsamplelocations);
    if (t && t->name) /* the driver may round the count up */
        gl4a_es.glGetTexLevelParameteriv(target, 0, GL_TEXTURE_SAMPLES, &t->samples);
}

/* Mutable multisample textures become immutable storage; re-specification recreates
 * the driver object under the same name. */
static void recreate_if_immutable(struct gl4a_context *ctx, GLenum target)
{
    struct gl4a_texture *t = bound_or_default(ctx, target);
    if (!t || !t->name || !t->immutable)
        return;
    GLuint name = t->name;
    gl4a_es.glDeleteTextures(1, &name);
    gl4a_es.glBindTexture(target, name);
    t->immutable = false;
}

/* GL allows glTexImage*Multisample with a zero size: the texture just has no storage.
 * ES immutable storage rejects that, so drop the driver's storage and stop here. */
static bool ms_image_empty(struct gl4a_context *ctx, GLenum target, GLenum internalformat,
                           GLsizei width, GLsizei height, GLsizei depth)
{
    if (width != 0 && height != 0 && depth != 0)
        return false;
    if (width < 0 || height < 0 || depth < 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "negative multisample texture size");
        return true;
    }
    struct gl4a_texture *t = bound_or_default(ctx, target);
    if (t && t->name) {
        t->internalformat = internalformat;
        t->fmt = gl4a_format_lookup(internalformat);
        t->width = width;
        t->height = height;
        t->depth = depth;
        t->samples = 0;
    }
    return true;
}

void GL4A_APIENTRY glTexImage2DMultisample(GLenum target, GLsizei samples,
                                           GLenum internalformat, GLsizei width, GLsizei height,
                                           GLboolean fixedsamplelocations)
{
    GET_CTX();
    if (target == GL_PROXY_TEXTURE_2D_MULTISAMPLE) {
        proxy_image(ctx, target, 0, internalformat, width, height, 1);
        return;
    }
    recreate_if_immutable(ctx, target);
    if (ms_image_empty(ctx, target, internalformat, width, height, 1))
        return;
    glTexStorage2DMultisample(target, samples, internalformat, width, height,
                              fixedsamplelocations);
}

void GL4A_APIENTRY glTexImage3DMultisample(GLenum target, GLsizei samples,
                                           GLenum internalformat, GLsizei width, GLsizei height,
                                           GLsizei depth, GLboolean fixedsamplelocations)
{
    GET_CTX();
    if (target == GL_PROXY_TEXTURE_2D_MULTISAMPLE_ARRAY) {
        proxy_image(ctx, target, 0, internalformat, width, height, depth);
        return;
    }
    recreate_if_immutable(ctx, target);
    if (ms_image_empty(ctx, target, internalformat, width, height, depth))
        return;
    glTexStorage3DMultisample(target, samples, internalformat, width, height, depth,
                              fixedsamplelocations);
}

/* ------------------------------------------------------------ compressed */

/* GL 4.5 8.7: with the compressed block size and width set, row length and skips
 * count whole blocks (height and depth enable the row and image ones). */
static bool compressed_unpack_applies(const struct gl4a_context *ctx,
                                      const struct gl4a_format_info *fmt)
{
    const __typeof__(ctx->unpack) *u = &ctx->unpack;
    if (!u->block_size || !u->block_w || !fmt->block_w)
        return false;
    return u->row_length || u->skip_pixels || (u->block_h && (u->skip_rows || u->image_height)) ||
           (u->block_d && u->skip_images);
}

/* The blocks of a w*h*d upload, tightly packed (ES has no block pixel storage). */
static void *pack_compressed_blocks(struct gl4a_context *ctx, const struct gl4a_format_info *fmt,
                                    const void *data, GLsizei w, GLsizei h, GLsizei d,
                                    GLsizei *image_size)
{
    const __typeof__(ctx->unpack) *u = &ctx->unpack;
    size_t bs = (size_t)u->block_size;
    int bw = u->block_w, bh = u->block_h ? u->block_h : fmt->block_h, bd = u->block_d ? u->block_d : 1;
    size_t nx = (size_t)(w + bw - 1) / bw, ny = (size_t)(h + bh - 1) / bh;
    size_t nz = (size_t)(d + bd - 1) / bd;
    size_t row = (u->row_length ? (size_t)(u->row_length + bw - 1) / bw : nx) * bs;
    size_t rows = u->block_h && u->image_height ? (size_t)(u->image_height + bh - 1) / bh : ny;
    size_t image = row * rows;
    size_t offset = (size_t)(u->skip_pixels / bw) * bs;
    if (u->block_h)
        offset += (size_t)(u->skip_rows / bh) * row;
    if (u->block_d)
        offset += (size_t)(u->skip_images / bd) * image;
    if (!nx || !ny || !nz) {
        *image_size = 0;
        return calloc(1, 1);
    }
    size_t total = offset + (nz - 1) * image + (ny - 1) * row + nx * bs;
    bool mapped;
    const uint8_t *src = client_pixels(ctx, data, total, &mapped);
    uint8_t *out = src ? malloc(nx * ny * nz * bs) : NULL;
    if (!out) {
        if (mapped)
            gl4a_unmap_buffer_internal(ctx, GL_PIXEL_UNPACK_BUFFER);
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "cannot read the compressed blocks");
        return NULL;
    }
    for (size_t z = 0; z < nz; z++)
        for (size_t y = 0; y < ny; y++)
            memcpy(out + (z * ny + y) * nx * bs, src + offset + z * image + y * row, nx * bs);
    if (mapped)
        gl4a_unmap_buffer_internal(ctx, GL_PIXEL_UNPACK_BUFFER);
    *image_size = (GLsizei)(nx * ny * nz * bs);
    return out;
}

static void compressed_upload(struct gl4a_context *ctx, struct gl4a_texture *t, GLenum target,
                              GLenum es_target, bool is3d, enum es_call call, GLint level,
                              const struct gl4a_format_info *fmt, GLint x, GLint y, GLint z,
                              GLsizei w, GLsizei h, GLsizei d, GLsizei image_size,
                              const void *data);

static void compressed_image(struct gl4a_context *ctx, GLenum target, enum es_call call,
                             GLint level, GLenum ifmt, GLint x, GLint y, GLint z, GLsizei w,
                             GLsizei h, GLsizei d, GLsizei image_size, const void *data)
{
    struct gl4a_texture *t = bound_or_default(ctx, target);
    if (t && gl4a_buffer_shadow_mapped(ctx->pixel_unpack_buffer)) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "pixel unpack buffer is mapped");
        return;
    }
    if (!t) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "compressed target %s", gl4a_enum_str(target));
        return;
    }
    const struct gl4a_format_info *fmt = call == ES_IMAGE ? gl4a_format_lookup(ifmt) : t->fmt;
    if (call == ES_SUBIMAGE && ifmt && (!fmt || fmt->gl != ifmt))
        fmt = gl4a_format_lookup(ifmt);
    if (!fmt || !(fmt->flags & GL4A_FMT_COMPRESSED)) {
        /* Generic compressed formats (GL_COMPRESSED_RGBA...) have no defined layout. */
        gl4a_set_error(ctx, GL_INVALID_ENUM, "compressed format %s", gl4a_enum_str(ifmt));
        return;
    }
    if (call == ES_IMAGE && !fits_3d(ctx, target, ifmt, fmt, "glCompressedTexImage3D"))
        return;
    if (call == ES_IMAGE && (level == 0 || !t->fmt)) {
        t->fmt = fmt;
        t->internalformat = ifmt;
        t->width = w;
        t->height = h;
        t->depth = d;
    }
    GLenum es_target = is_cube_face(target) ? target : gl4a_es_tex_target(target);
    bool is3d = es_target == GL_TEXTURE_3D || es_target == GL_TEXTURE_2D_ARRAY ||
                es_target == GL_TEXTURE_CUBE_MAP_ARRAY;
    void *packed = NULL;
    GLuint unpack_buffer = ctx->pixel_unpack_buffer;
    if (data && compressed_unpack_applies(ctx, fmt)) {
        packed = pack_compressed_blocks(ctx, fmt, data, w, h, is3d ? d : 1, &image_size);
        if (!packed)
            return;
        data = packed;
        if (unpack_buffer) {
            /* the blocks now come from client memory */
            gl4a_es.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
            ctx->pixel_unpack_buffer = 0;
        }
    }
    compressed_upload(ctx, t, target, es_target, is3d, call, level, fmt, x, y, z, w, h, d,
                      image_size, data);
    if (packed && unpack_buffer) {
        ctx->pixel_unpack_buffer = unpack_buffer;
        gl4a_es.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack_buffer);
    }
    free(packed);
}

static void compressed_upload(struct gl4a_context *ctx, struct gl4a_texture *t, GLenum target,
                              GLenum es_target, bool is3d, enum es_call call, GLint level,
                              const struct gl4a_format_info *fmt, GLint x, GLint y, GLint z,
                              GLsizei w, GLsizei h, GLsizei d, GLsizei image_size,
                              const void *data)
{
    if (fmt->flags & GL4A_FMT_NATIVE_COMPRESSED) {
        /* Pixel storage does not apply to compressed images (blocks were repacked by the
         * caller), but some drivers (Mali with ASTC) apply row length and image height */
        GLuint unpack_buffer = ctx->pixel_unpack_buffer;
        es_unpack_reset(ctx);
        if (unpack_buffer)
            gl4a_es.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack_buffer);
        if (call == ES_IMAGE) {
            if (is3d)
                gl4a_es.glCompressedTexImage3D(es_target, level, fmt->es, w, h, d, 0,
                                               image_size, data);
            else
                gl4a_es.glCompressedTexImage2D(es_target, level, fmt->es, w, h, 0, image_size,
                                               data);
        } else {
            if (is3d)
                gl4a_es.glCompressedTexSubImage3D(es_target, level, x, y, z, w, h, d, fmt->es,
                                                  image_size, data);
            else
                gl4a_es.glCompressedTexSubImage2D(es_target, level, x, y, w, h, fmt->es,
                                                  image_size, data);
        }
        es_unpack_restore(ctx);
        return;
    }
    /* CPU decode */
    bool mapped;
    const void *src = client_pixels(ctx, data, image_size, &mapped);
    if (!src && data) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "cannot access pixel unpack buffer");
        return;
    }
    void *dec = NULL;
    if (src) {
        int bpp = gl4a_pixel_bytes(fmt->format, fmt->type);
        dec = malloc((size_t)w * h * (d > 0 ? d : 1) * bpp + 1);
        if (!gl4a_decompress(fmt, src, image_size, w, h, d, dec)) {
            free(dec);
            if (mapped)
                gl4a_unmap_buffer_internal(ctx, GL_PIXEL_UNPACK_BUFFER);
            gl4a_set_error(ctx, GL_INVALID_VALUE, "bad compressed image (%s, %d bytes)",
                           gl4a_enum_str(fmt->gl), image_size);
            return;
        }
    }
    if (mapped)
        gl4a_unmap_buffer_internal(ctx, GL_PIXEL_UNPACK_BUFFER);
    es_unpack_reset(ctx);
    es_tex_call(t, target, call, level, fmt->es, x, y, z, w, h, d, fmt->format, fmt->type, dec);
    es_unpack_restore(ctx);
    free(dec);
}

void GL4A_APIENTRY glCompressedTexImage1D(GLenum target, GLint level, GLenum internalformat,
                                          GLsizei width, GLint border, GLsizei imageSize,
                                          const void *data)
{
    GET_CTX();
    compressed_image(ctx, target, ES_IMAGE, level, internalformat, 0, 0, 0, width, 1, 1,
                     imageSize, data);
}

void GL4A_APIENTRY glCompressedTexImage2D(GLenum target, GLint level, GLenum internalformat,
                                          GLsizei width, GLsizei height, GLint border,
                                          GLsizei imageSize, const void *data)
{
    GET_CTX();
    if (is_proxy(target)) {
        proxy_image(ctx, target, level, internalformat, width, height, 1);
        return;
    }
    compressed_image(ctx, target, ES_IMAGE, level, internalformat, 0, 0, 0, width, height, 1,
                     imageSize, data);
}

void GL4A_APIENTRY glCompressedTexImage3D(GLenum target, GLint level, GLenum internalformat,
                                          GLsizei width, GLsizei height, GLsizei depth,
                                          GLint border, GLsizei imageSize, const void *data)
{
    GET_CTX();
    compressed_image(ctx, target, ES_IMAGE, level, internalformat, 0, 0, 0, width, height,
                     depth, imageSize, data);
}

void GL4A_APIENTRY glCompressedTexSubImage1D(GLenum target, GLint level, GLint xoffset,
                                             GLsizei width, GLenum format, GLsizei imageSize,
                                             const void *data)
{
    GET_CTX();
    compressed_image(ctx, target, ES_SUBIMAGE, level, format, xoffset, 0, 0, width, 1, 1,
                     imageSize, data);
}

void GL4A_APIENTRY glCompressedTexSubImage2D(GLenum target, GLint level, GLint xoffset,
                                             GLint yoffset, GLsizei width, GLsizei height,
                                             GLenum format, GLsizei imageSize, const void *data)
{
    GET_CTX();
    compressed_image(ctx, target, ES_SUBIMAGE, level, format, xoffset, yoffset, 0, width,
                     height, 1, imageSize, data);
}

void GL4A_APIENTRY glCompressedTexSubImage3D(GLenum target, GLint level, GLint xoffset,
                                             GLint yoffset, GLint zoffset, GLsizei width,
                                             GLsizei height, GLsizei depth, GLenum format,
                                             GLsizei imageSize, const void *data)
{
    GET_CTX();
    compressed_image(ctx, target, ES_SUBIMAGE, level, format, xoffset, yoffset, zoffset, width,
                     height, depth, imageSize, data);
}

/* ------------------------------------------------------------ copies */

void GL4A_APIENTRY glCopyTexImage1D(GLenum target, GLint level, GLenum internalformat, GLint x,
                                    GLint y, GLsizei width, GLint border)
{
    GET_CTX();
    tex_image(ctx, target, ES_IMAGE, level, internalformat, 0, 0, 0, width, 1, 1, GL_RGBA,
              GL_UNSIGNED_BYTE, NULL);
    gl4a_es.glCopyTexSubImage2D(GL_TEXTURE_2D, level, 0, 0, x, y, width, 1);
}

void GL4A_APIENTRY glCopyTexImage2D(GLenum target, GLint level, GLenum internalformat, GLint x,
                                    GLint y, GLsizei width, GLsizei height, GLint border)
{
    GET_CTX();
    struct gl4a_texture *t = bound_or_default(ctx, target);
    if (!t) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glCopyTexImage2D(%s)", gl4a_enum_str(target));
        return;
    }
    tex_image(ctx, target, ES_IMAGE, level, internalformat, 0, 0, 0, width, height, 1, GL_RGBA,
              GL_UNSIGNED_BYTE, NULL);
    bool resolved = gl4a_begin_resolved_read(ctx, x, y, width, height);
    if (t->kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY) {
        for (GLsizei i = 0; i < height; i++)
            gl4a_es.glCopyTexSubImage3D(GL_TEXTURE_2D_ARRAY, level, 0, 0, i, x, y + i, width, 1);
    } else {
        GLenum es_target = is_cube_face(target) ? target : gl4a_es_tex_target(target);
        gl4a_es.glCopyTexSubImage2D(es_target, level, 0, 0, x, y, width, height);
    }
    if (resolved)
        gl4a_end_resolved_read(ctx);
}

void GL4A_APIENTRY glCopyTexSubImage1D(GLenum target, GLint level, GLint xoffset, GLint x,
                                       GLint y, GLsizei width)
{
    GET_CTX();
    gl4a_es.glCopyTexSubImage2D(GL_TEXTURE_2D, level, xoffset, 0, x, y, width, 1);
}

void GL4A_APIENTRY glCopyTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset,
                                       GLint x, GLint y, GLsizei width, GLsizei height)
{
    GET_CTX();
    bool resolved = gl4a_begin_resolved_read(ctx, x, y, width, height);
    if (target == GL_TEXTURE_1D_ARRAY) {
        for (GLsizei i = 0; i < height; i++)
            gl4a_es.glCopyTexSubImage3D(GL_TEXTURE_2D_ARRAY, level, xoffset, 0, yoffset + i, x,
                                        y + i, width, 1);
    } else {
        GLenum es_target = is_cube_face(target) ? target : gl4a_es_tex_target(target);
        gl4a_es.glCopyTexSubImage2D(es_target, level, xoffset, yoffset, x, y, width, height);
    }
    if (resolved)
        gl4a_end_resolved_read(ctx);
}

/* ------------------------------------------------------------ parameters */

static GLenum map_wrap(GLint v)
{
    if (v == GL_CLAMP_TO_BORDER && !gl4a_caps.texture_border_clamp)
        return GL_CLAMP_TO_EDGE;
    if (v == GL4A_CLAMP)
        return gl4a_caps.texture_border_clamp ? GL_CLAMP_TO_BORDER : GL_CLAMP_TO_EDGE;
    if (v == GL_MIRROR_CLAMP_TO_EDGE)
        return GL_MIRRORED_REPEAT;
    return v;
}

/* Returns false if the parameter was fully handled (or rejected) here. */
static bool tex_param_filter(struct gl4a_context *ctx, struct gl4a_texture *t, GLenum pname,
                             const GLfloat *fv, const GLint *iv, GLint *mapped)
{
    GLint v = iv ? iv[0] : (GLint)fv[0];
    switch (pname) {
    case GL_TEXTURE_LOD_BIAS:
        if (t)
            t->lod_bias = fv ? fv[0] : (GLfloat)iv[0];
        GL4A_WARN_ONCE("GL_TEXTURE_LOD_BIAS is not supported by OpenGL ES; ignored");
        return false;
    case GL_TEXTURE_WRAP_S: case GL_TEXTURE_WRAP_T: case GL_TEXTURE_WRAP_R:
        *mapped = map_wrap(v);
        return true;
    case GL4A_TEXTURE_BORDER_COLOR:
        return gl4a_caps.texture_border_clamp;
    case GL_TEXTURE_MIN_FILTER:
        if (t && t->kind == GL4A_TEX_RECT_AS_2D && v != GL_NEAREST && v != GL_LINEAR) {
            gl4a_set_error(ctx, GL_INVALID_ENUM, "mipmap filter on rectangle texture");
            return false;
        }
        *mapped = v;
        return true;
    case GL_TEXTURE_MAX_ANISOTROPY:
        return gl4a_caps.anisotropic;
    case GL_TEXTURE_BASE_LEVEL:
        if (t) t->base_level = v;
        *mapped = v;
        return true;
    case GL_TEXTURE_MAX_LEVEL:
        if (t) t->max_level = v;
        *mapped = v;
        return true;
    }
    *mapped = v;
    return true;
}

static GLenum param_target(GLenum target)
{
    return gl4a_es_tex_target(target);
}

void GL4A_APIENTRY glTexParameteri(GLenum target, GLenum pname, GLint param)
{
    GET_CTX();
    struct gl4a_texture *t = bound_or_default(ctx, target);
    GLint m;
    if (pname == GL_TEXTURE_SWIZZLE_RGBA) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "GL_TEXTURE_SWIZZLE_RGBA needs a vector");
        return;
    }
    if (tex_param_filter(ctx, t, pname, NULL, &param, &m))
        gl4a_es.glTexParameteri(param_target(target), pname, m);
}

void GL4A_APIENTRY glTexParameterf(GLenum target, GLenum pname, GLfloat param)
{
    GET_CTX();
    struct gl4a_texture *t = bound_or_default(ctx, target);
    GLint m;
    if (!tex_param_filter(ctx, t, pname, &param, NULL, &m))
        return;
    switch (pname) {
    case GL_TEXTURE_WRAP_S: case GL_TEXTURE_WRAP_T: case GL_TEXTURE_WRAP_R:
    case GL_TEXTURE_MIN_FILTER:
        gl4a_es.glTexParameteri(param_target(target), pname, m);
        return;
    }
    gl4a_es.glTexParameterf(param_target(target), pname, param);
}

void GL4A_APIENTRY glTexParameteriv(GLenum target, GLenum pname, const GLint *params)
{
    GET_CTX();
    if (pname == GL_TEXTURE_SWIZZLE_RGBA) {
        GLenum es_target = param_target(target);
        gl4a_es.glTexParameteri(es_target, GL_TEXTURE_SWIZZLE_R, params[0]);
        gl4a_es.glTexParameteri(es_target, GL_TEXTURE_SWIZZLE_G, params[1]);
        gl4a_es.glTexParameteri(es_target, GL_TEXTURE_SWIZZLE_B, params[2]);
        gl4a_es.glTexParameteri(es_target, GL_TEXTURE_SWIZZLE_A, params[3]);
        return;
    }
    if (pname == GL4A_TEXTURE_BORDER_COLOR) {
        if (gl4a_caps.texture_border_clamp)
            gl4a_es.glTexParameteriv(param_target(target), pname, params);
        return;
    }
    glTexParameteri(target, pname, params[0]);
}

void GL4A_APIENTRY glTexParameterfv(GLenum target, GLenum pname, const GLfloat *params)
{
    GET_CTX();
    if (pname == GL4A_TEXTURE_BORDER_COLOR) {
        if (gl4a_caps.texture_border_clamp)
            gl4a_es.glTexParameterfv(param_target(target), pname, params);
        return;
    }
    if (pname == GL_TEXTURE_SWIZZLE_RGBA) {
        GLint iv[4] = { (GLint)params[0], (GLint)params[1], (GLint)params[2], (GLint)params[3] };
        glTexParameteriv(target, pname, iv);
        return;
    }
    glTexParameterf(target, pname, params[0]);
}

void GL4A_APIENTRY glTexParameterIiv(GLenum target, GLenum pname, const GLint *params)
{
    GET_CTX();
    if (pname == GL4A_TEXTURE_BORDER_COLOR) {
        if (gl4a_es.glTexParameterIiv)
            gl4a_es.glTexParameterIiv(param_target(target), pname, params);
        return;
    }
    glTexParameteriv(target, pname, params);
}

void GL4A_APIENTRY glTexParameterIuiv(GLenum target, GLenum pname, const GLuint *params)
{
    GET_CTX();
    if (pname == GL4A_TEXTURE_BORDER_COLOR) {
        if (gl4a_es.glTexParameterIuiv)
            gl4a_es.glTexParameterIuiv(param_target(target), pname, params);
        return;
    }
    glTexParameteriv(target, pname, (const GLint *)params);
}

static bool get_tex_param_special(struct gl4a_context *ctx, GLenum target, GLenum pname,
                                  GLfloat *out, int *n)
{
    struct gl4a_texture *t = bound_or_default(ctx, target);
    *n = 1;
    switch (pname) {
    case GL_TEXTURE_LOD_BIAS:
        *out = t ? t->lod_bias : 0;
        return true;
    case GL_TEXTURE_SWIZZLE_RGBA: {
        GLint v;
        GLenum es_target = param_target(target);
        static const GLenum p[4] = { GL_TEXTURE_SWIZZLE_R, GL_TEXTURE_SWIZZLE_G,
                                     GL_TEXTURE_SWIZZLE_B, GL_TEXTURE_SWIZZLE_A };
        for (int i = 0; i < 4; i++) {
            gl4a_es.glGetTexParameteriv(es_target, p[i], &v);
            out[i] = (GLfloat)v;
        }
        *n = 4;
        return true;
    }
    case GL4A_TEXTURE_BORDER_COLOR:
        if (gl4a_caps.texture_border_clamp)
            return false;
        out[0] = out[1] = out[2] = out[3] = 0;
        *n = 4;
        return true;
    case GL_TEXTURE_VIEW_MIN_LEVEL: *out = t ? t->view_min_level : 0; return true;
    case GL_TEXTURE_VIEW_NUM_LEVELS: *out = t ? t->view_num_levels : 0; return true;
    case GL_TEXTURE_VIEW_MIN_LAYER: *out = t ? t->view_min_layer : 0; return true;
    case GL_TEXTURE_VIEW_NUM_LAYERS: *out = t ? t->view_num_layers : 0; return true;
    case GL_TEXTURE_IMMUTABLE_LEVELS: *out = t ? t->immutable_levels : 0; return true;
    case GL_TEXTURE_IMMUTABLE_FORMAT: *out = t ? t->immutable : 0; return true;
    }
    return false;
}

void GL4A_APIENTRY glGetTexParameteriv(GLenum target, GLenum pname, GLint *params)
{
    GET_CTX();
    GLfloat f[4];
    int n;
    if (get_tex_param_special(ctx, target, pname, f, &n)) {
        for (int i = 0; i < n; i++)
            params[i] = (GLint)f[i];
        return;
    }
    gl4a_es.glGetTexParameteriv(param_target(target), pname, params);
}

void GL4A_APIENTRY glGetTexParameterfv(GLenum target, GLenum pname, GLfloat *params)
{
    GET_CTX();
    int n;
    if (get_tex_param_special(ctx, target, pname, params, &n))
        return;
    gl4a_es.glGetTexParameterfv(param_target(target), pname, params);
}

void GL4A_APIENTRY glGetTexParameterIiv(GLenum target, GLenum pname, GLint *params)
{
    GET_CTX();
    if (pname == GL4A_TEXTURE_BORDER_COLOR && gl4a_es.glGetTexParameterIiv) {
        gl4a_es.glGetTexParameterIiv(param_target(target), pname, params);
        return;
    }
    glGetTexParameteriv(target, pname, params);
}

void GL4A_APIENTRY glGetTexParameterIuiv(GLenum target, GLenum pname, GLuint *params)
{
    GET_CTX();
    if (pname == GL4A_TEXTURE_BORDER_COLOR && gl4a_es.glGetTexParameterIuiv) {
        gl4a_es.glGetTexParameterIuiv(param_target(target), pname, params);
        return;
    }
    glGetTexParameteriv(target, pname, (GLint *)params);
}

/* Sampler objects share the desktop-only parameter handling. */
void GL4A_APIENTRY glSamplerParameteri(GLuint sampler, GLenum pname, GLint param)
{
    GET_CTX();
    GLint m;
    if (tex_param_filter(ctx, NULL, pname, NULL, &param, &m))
        gl4a_es.glSamplerParameteri(sampler, pname, m);
}

void GL4A_APIENTRY glSamplerParameterf(GLuint sampler, GLenum pname, GLfloat param)
{
    GET_CTX();
    GLint m;
    if (!tex_param_filter(ctx, NULL, pname, &param, NULL, &m))
        return;
    if (pname == GL_TEXTURE_WRAP_S || pname == GL_TEXTURE_WRAP_T || pname == GL_TEXTURE_WRAP_R)
        gl4a_es.glSamplerParameteri(sampler, pname, m);
    else
        gl4a_es.glSamplerParameterf(sampler, pname, param);
}

void GL4A_APIENTRY glSamplerParameteriv(GLuint sampler, GLenum pname, const GLint *param)
{
    GET_CTX();
    if (pname == GL4A_TEXTURE_BORDER_COLOR) {
        if (gl4a_caps.texture_border_clamp)
            gl4a_es.glSamplerParameteriv(sampler, pname, param);
        return;
    }
    glSamplerParameteri(sampler, pname, param[0]);
}

void GL4A_APIENTRY glSamplerParameterfv(GLuint sampler, GLenum pname, const GLfloat *param)
{
    GET_CTX();
    if (pname == GL4A_TEXTURE_BORDER_COLOR) {
        if (gl4a_caps.texture_border_clamp)
            gl4a_es.glSamplerParameterfv(sampler, pname, param);
        return;
    }
    glSamplerParameterf(sampler, pname, param[0]);
}

void GL4A_APIENTRY glSamplerParameterIiv(GLuint sampler, GLenum pname, const GLint *param)
{
    GET_CTX();
    if (pname == GL4A_TEXTURE_BORDER_COLOR) {
        if (gl4a_es.glSamplerParameterIiv)
            gl4a_es.glSamplerParameterIiv(sampler, pname, param);
        return;
    }
    glSamplerParameteri(sampler, pname, param[0]);
}

void GL4A_APIENTRY glSamplerParameterIuiv(GLuint sampler, GLenum pname, const GLuint *param)
{
    GET_CTX();
    if (pname == GL4A_TEXTURE_BORDER_COLOR) {
        if (gl4a_es.glSamplerParameterIuiv)
            gl4a_es.glSamplerParameterIuiv(sampler, pname, param);
        return;
    }
    glSamplerParameteri(sampler, pname, (GLint)param[0]);
}

void GL4A_APIENTRY glGenerateMipmap(GLenum target)
{
    GET_CTX();
    if (target == GL_TEXTURE_RECTANGLE) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glGenerateMipmap(GL_TEXTURE_RECTANGLE)");
        return;
    }
    gl4a_es.glGenerateMipmap(gl4a_es_tex_target(target));
}

/* ------------------------------------------------------------ level queries */

static bool level_param_from_meta(struct gl4a_texture *t, GLint level, GLenum pname, GLint *v)
{
    GLint w = GL4A_MAX(1, t->width >> level), h = GL4A_MAX(1, t->height >> level);
    GLint d = t->depth;
    if (t->es_target == GL_TEXTURE_3D)
        d = GL4A_MAX(1, t->depth >> level);
    if (t->kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY)
        h = t->height;
    if (!t->fmt) {
        w = h = d = 0;
    }
    switch (pname) {
    case GL_TEXTURE_WIDTH: *v = w; return true;
    case GL_TEXTURE_HEIGHT: *v = h; return true;
    case GL_TEXTURE_DEPTH: *v = d; return true;
    case GL_TEXTURE_INTERNAL_FORMAT: *v = t->fmt ? (GLint)t->internalformat : GL_RGBA; return true;
    case GL_TEXTURE_COMPRESSED:
        *v = t->fmt && (t->fmt->flags & GL4A_FMT_COMPRESSED) && t->fmt->block_w;
        return true;
    case GL_TEXTURE_COMPRESSED_IMAGE_SIZE:
        if (!t->fmt || !t->fmt->block_w)
            return false;
        *v = (GLint)gl4a_compressed_size(t->fmt, w, h, d);
        return true;
    case GL_TEXTURE_BUFFER_DATA_STORE_BINDING: *v = t->buffer; return true;
    case GL_TEXTURE_RED_SIZE: case GL_TEXTURE_GREEN_SIZE:
    case GL_TEXTURE_BLUE_SIZE: case GL_TEXTURE_ALPHA_SIZE: {
        int bits = gl4a_format_app_bits(t->fmt, (int)(pname - GL_TEXTURE_RED_SIZE), NULL);
        if (bits < 0)
            return false;
        *v = bits;
        return true;
    }
    case GL_TEXTURE_RED_TYPE: case GL_TEXTURE_GREEN_TYPE:
    case GL_TEXTURE_BLUE_TYPE: case GL_TEXTURE_ALPHA_TYPE: {
        GLenum type;
        if (gl4a_format_app_bits(t->fmt, (int)(pname - GL_TEXTURE_RED_TYPE), &type) < 0)
            return false;
        *v = (GLint)type;
        return true;
    }
    }
    return false;
}

static void get_level_param(struct gl4a_context *ctx, GLenum target, GLint level, GLenum pname,
                            GLint *iv, GLfloat *fv)
{
    if (is_proxy(target)) {
        GLint v = 0;
        for (int i = 0; i < 10; i++) {
            if (proxies[i].target != target)
                continue;
            switch (pname) {
            case GL_TEXTURE_WIDTH: v = proxies[i].w; break;
            case GL_TEXTURE_HEIGHT: v = proxies[i].h; break;
            case GL_TEXTURE_DEPTH: v = proxies[i].d; break;
            case GL_TEXTURE_INTERNAL_FORMAT: v = proxies[i].ifmt; break;
            }
        }
        if (iv) *iv = v;
        if (fv) *fv = (GLfloat)v;
        return;
    }
    struct gl4a_texture *t = bound_or_default(ctx, target);
    GLint v;
    if (t && level_param_from_meta(t, level, pname, &v)) {
        if (iv) *iv = v;
        if (fv) *fv = (GLfloat)v;
        return;
    }
    if (!gl4a_es.glGetTexLevelParameteriv) {
        if (iv) *iv = 0;
        if (fv) *fv = 0;
        return;
    }
    GLenum es_target = is_cube_face(target) ? target : gl4a_es_tex_target(target);
    if (iv)
        gl4a_es.glGetTexLevelParameteriv(es_target, level, pname, iv);
    else
        gl4a_es.glGetTexLevelParameterfv(es_target, level, pname, fv);
}

void GL4A_APIENTRY glGetTexLevelParameteriv(GLenum target, GLint level, GLenum pname,
                                            GLint *params)
{
    GET_CTX();
    get_level_param(ctx, target, level, pname, params, NULL);
}

void GL4A_APIENTRY glGetTexLevelParameterfv(GLenum target, GLint level, GLenum pname,
                                            GLfloat *params)
{
    GET_CTX();
    get_level_param(ctx, target, level, pname, NULL, params);
}

/* ------------------------------------------------------------ texture buffers */

static GLenum tex_buffer_format(GLenum ifmt)
{
    switch (ifmt) {
    case GL_R16: case GL_RG16: case GL_RGBA16:
        GL4A_WARN_ONCE("16-bit normalized texture buffers are unsupported on ES; using 16F");
        return ifmt == GL_R16 ? GL_R16F : ifmt == GL_RG16 ? GL_RG16F : GL_RGBA16F;
    }
    return ifmt;
}

void GL4A_APIENTRY glTexBuffer(GLenum target, GLenum internalformat, GLuint buffer)
{
    GET_CTX();
    if (!gl4a_es.glTexBuffer) {
        gl4a_missing_es("glTexBuffer");
        return;
    }
    struct gl4a_texture *t = bound_or_default(ctx, target);
    if (t) {
        t->buffer = buffer;
        t->internalformat = internalformat;
    }
    if (target != GL_TEXTURE_BUFFER) {
        gl4a_es.glTexBuffer(target, tex_buffer_format(internalformat), buffer);
        return;
    }
    gl4a_tbo_attach(t ? t->name : 0, tex_buffer_format(internalformat), buffer, 0, -1);
}

void GL4A_APIENTRY glTexBufferRange(GLenum target, GLenum internalformat, GLuint buffer,
                                    GLintptr offset, GLsizeiptr size)
{
    GET_CTX();
    if (!gl4a_es.glTexBufferRange) {
        gl4a_missing_es("glTexBufferRange");
        return;
    }
    struct gl4a_texture *t = bound_or_default(ctx, target);
    if (t) {
        t->buffer = buffer;
        t->internalformat = internalformat;
    }
    if (target != GL_TEXTURE_BUFFER) {
        gl4a_es.glTexBufferRange(target, tex_buffer_format(internalformat), buffer, offset, size);
        return;
    }
    gl4a_tbo_attach(t ? t->name : 0, tex_buffer_format(internalformat), buffer, offset, size);
}

/* ------------------------------------------------------------ misc */

void GL4A_APIENTRY glInvalidateTexImage(GLuint texture, GLint level)
{
    (void)texture;
    (void)level;
}

void GL4A_APIENTRY glInvalidateTexSubImage(GLuint texture, GLint level, GLint xoffset,
                                           GLint yoffset, GLint zoffset, GLsizei width,
                                           GLsizei height, GLsizei depth)
{
}

void GL4A_APIENTRY glTextureView(GLuint texture, GLenum target, GLuint origtexture,
                                 GLenum internalformat, GLuint minlevel, GLuint numlevels,
                                 GLuint minlayer, GLuint numlayers)
{
    GET_CTX();
    struct gl4a_texture *t = gl4a_texture_get(texture, true);
    struct gl4a_texture *o = gl4a_texture_get(origtexture, false);
    if (!o || !o->immutable) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glTextureView: origtexture not immutable");
        return;
    }
    const struct gl4a_format_info *fmt = gl4a_format_lookup(internalformat);
    if (!fmt) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glTextureView format %s",
                       gl4a_enum_str(internalformat));
        return;
    }
    PFNGLTEXTUREVIEWPROC view = (PFNGLTEXTUREVIEWPROC)gl4a_es.glTextureViewOES;
    if (!view)
        view = (PFNGLTEXTUREVIEWPROC)gl4a_es.glTextureViewEXT;
    if (!view && !gl4a_es.glCopyImageSubData) {
        gl4a_missing_es("glTextureView");
        return;
    }
    init_new_texture(t, target);
    /* level 0 of the view is level minlevel of the original */
    GLint w = GL4A_MAX(1, o->width >> minlevel), h = GL4A_MAX(1, o->height >> minlevel);
    GLint d = o->es_target == GL_TEXTURE_3D ? GL4A_MAX(1, o->depth >> minlevel) : (GLint)numlayers;
    if (t->kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY)
        h = (GLint)numlayers;
    t->fmt = fmt;
    t->internalformat = internalformat;
    t->width = w;
    t->height = h;
    t->depth = d;
    t->immutable = true;
    t->immutable_levels = numlevels;
    t->is_view = true;
    t->view_min_level = minlevel;
    t->view_num_levels = numlevels;
    t->view_min_layer = minlayer;
    t->view_num_layers = numlayers;
    GLenum es_target = gl4a_es_tex_target(target);
    if (view) {
        view(texture, es_target, origtexture, fmt->es, minlevel, numlevels, minlayer, numlayers);
        return;
    }
    /* No texture views in the driver: give the view its own storage and copy the
     * selected levels/layers. Formats must be view-compatible (same texel size),
     * which is also what glCopyImageSubData requires. Later writes to either
     * texture are not shared. */
    GL4A_WARN_ONCE("texture views are emulated with copies on this driver; writes made after "
                   "glTextureView are not shared between the view and its original");
    GLint prev = (GLint)gl4a_tex_binding_es(ctx, es_target);
    gl4a_es.glBindTexture(es_target, texture);
    bool layered = es_target == GL_TEXTURE_2D_ARRAY || es_target == GL_TEXTURE_CUBE_MAP_ARRAY ||
                   es_target == GL_TEXTURE_3D;
    GLint es_h = t->kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY || t->kind == GL4A_TEX_1D_AS_2D ? 1 : h;
    if (layered)
        gl4a_es.glTexStorage3D(es_target, numlevels, fmt->es, w, es_h, d);
    else
        gl4a_es.glTexStorage2D(es_target, numlevels, fmt->es, w, es_h);
    for (GLuint l = 0; l < numlevels; l++) {
        GLint lw = GL4A_MAX(1, w >> l), lh = GL4A_MAX(1, es_h >> l);
        GLint ld = es_target == GL_TEXTURE_3D ? GL4A_MAX(1, d >> l)
                   : es_target == GL_TEXTURE_CUBE_MAP ? 6 : layered ? d : 1;
        gl4a_es.glCopyImageSubData(origtexture, o->es_target, (GLint)(minlevel + l), 0, 0,
                                   (GLint)minlayer, texture, es_target, (GLint)l, 0, 0, 0, lw,
                                   lh, ld);
    }
    gl4a_es.glBindTexture(es_target, prev);
}

/* ------------------------------------------------------------ readback */

/* Converts a tightly packed temporary image (tf/tt) into the app's format/type
 * using the desktop pack state, writing to client memory or the pack buffer. */
static void deliver_pixels(struct gl4a_context *ctx, const void *tmp, GLenum tf, GLenum tt,
                           GLsizei w, GLsizei h, GLenum format, GLenum type, void *pixels)
{
    int tbpp = gl4a_pixel_bytes(tf, tt);
    struct gl4a_pixel_store ps = store_of(ctx, true);
    ps.image_height = 0;
    ps.skip_images = 0; /* one 2D image; get_tex_region places the layers */
    size_t row, image, total;
    size_t off = gl4a_image_layout(&ps, format, type, w, h, 1, &row, &image, &total);
    if (!gl4a_pixel_bytes(format, type)) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "readback format/type %s/%s", gl4a_enum_str(format),
                       gl4a_enum_str(type));
        return;
    }
    uint8_t *dst = pixels;
    bool mapped = false;
    struct gl4a_buffer *pack = ctx->pixel_pack_buffer
                               ? gl4a_buffer_get(ctx->pixel_pack_buffer, false) : NULL;
    if (pack && pack->mapped && !(pack->map_access & GL_MAP_PERSISTENT_BIT)) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glReadPixels: pack buffer is mapped");
        return;
    }
    if (pack && pack->mapped) {
        /* the application's persistent mapping stays; ES cannot map it twice */
        dst = (uint8_t *)pack->map_ptr + ((GLintptr)pixels - pack->map_offset);
    } else if (ctx->pixel_pack_buffer) {
        gl4a_es.glBindBuffer(GL_PIXEL_PACK_BUFFER, ctx->pixel_pack_buffer);
        dst = gl4a_es.glMapBufferRange(GL_PIXEL_PACK_BUFFER, (GLintptr)pixels, total,
                                       GL_MAP_WRITE_BIT);
        mapped = dst != NULL;
        if (!dst) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "cannot map pixel pack buffer");
            return;
        }
    }
    struct gl4a_image si = { (void *)tmp, tf, tt, (size_t)w * tbpp, (size_t)w * h * tbpp, false };
    struct gl4a_image di = { dst + off, format, type, row, image, false };
    if (!gl4a_convert_image(&si, &di, w, h, 1))
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "readback: cannot convert to %s/%s",
                       gl4a_enum_str(format), gl4a_enum_str(type));
    if (ps.swap_bytes) {
        int eb = gl4a_type_bytes(type);
        for (int yy = 0; yy < h; yy++) {
            uint8_t *p = dst + off + yy * row;
            size_t n = (size_t)w * gl4a_pixel_bytes(format, type) / (eb ? eb : 1);
            for (size_t i = 0; i < n; i++, p += eb) {
                if (eb == 2) {
                    uint8_t t0 = p[0];
                    p[0] = p[1];
                    p[1] = t0;
                } else if (eb == 4) {
                    uint32_t v;
                    memcpy(&v, p, 4);
                    v = __builtin_bswap32(v);
                    memcpy(p, &v, 4);
                }
            }
        }
    }
    if (mapped)
        gl4a_es.glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
}

static void read_depth_stencil(struct gl4a_context *ctx, GLint x, GLint y, GLsizei w,
                               GLsizei h, GLenum format, GLenum type, void *pixels)
{
    size_t n = (size_t)w * h;
    float *d = format != GL_STENCIL_INDEX ? malloc(n * sizeof(float)) : NULL;
    uint8_t *s = format != GL_DEPTH_COMPONENT ? malloc(n) : NULL;
    if (gl4a_read_depth_stencil(ctx, x, y, w, h, d, s)) {
        if (format == GL_DEPTH_COMPONENT) {
            deliver_pixels(ctx, d, GL_DEPTH_COMPONENT, GL_FLOAT, w, h, format, type, pixels);
        } else if (format == GL_STENCIL_INDEX) {
            deliver_pixels(ctx, s, GL_STENCIL_INDEX, GL_UNSIGNED_BYTE, w, h, format, type, pixels);
        } else {
            uint32_t *ds = malloc(n * 8);
            for (size_t i = 0; i < n; i++) {
                memcpy(&ds[i * 2], &d[i], 4);
                ds[i * 2 + 1] = s[i];
            }
            deliver_pixels(ctx, ds, GL_DEPTH_STENCIL, GL_FLOAT_32_UNSIGNED_INT_24_8_REV, w, h,
                           format, type, pixels);
            free(ds);
        }
    }
    free(d);
    free(s);
}

/* Reads pixels from the bound ES read framebuffer and converts them to the desktop
 * format/type with the desktop pack state (into a pack buffer if one is bound). */
static void read_pixels_resolved(struct gl4a_context *ctx, GLint x, GLint y, GLsizei w,
                                 GLsizei h, GLenum format, GLenum type, void *pixels);

/* GL_INVALID_OPERATION rules of glReadPixels against the read framebuffer. */
static bool read_format_valid(struct gl4a_context *ctx, GLenum format, GLenum type)
{
    bool ok = gl4a_pixel_combo_valid(format, type);
    GLint obj = GL_NONE;
    if (ok && (format == GL_DEPTH_COMPONENT || format == GL_DEPTH_STENCIL)) {
        gl4a_es.glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                                                      GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &obj);
        ok = obj != GL_NONE;
    }
    if (ok && (format == GL_STENCIL_INDEX || format == GL_DEPTH_STENCIL)) {
        obj = GL_NONE;
        gl4a_es.glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, GL_STENCIL_ATTACHMENT,
                                                      GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &obj);
        ok = obj != GL_NONE;
    }
    if (!ok)
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glReadPixels: format %s and type %s",
                       gl4a_enum_str(format), gl4a_enum_str(type));
    return ok;
}

static void read_pixels(struct gl4a_context *ctx, GLint x, GLint y, GLsizei w, GLsizei h,
                        GLenum format, GLenum type, void *pixels)
{
    if (gl4a_buffer_shadow_mapped(ctx->pixel_pack_buffer)) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "pixel pack buffer is mapped");
        return;
    }
    bool color = format != GL_DEPTH_COMPONENT && format != GL_STENCIL_INDEX &&
                 format != GL_DEPTH_STENCIL;
    bool resolved = color && gl4a_begin_resolved_read(ctx, x, y, w, h);
    read_pixels_resolved(ctx, x, y, w, h, format, type, pixels);
    if (resolved)
        gl4a_end_resolved_read(ctx);
}

static void read_pixels_resolved(struct gl4a_context *ctx, GLint x, GLint y, GLsizei w,
                                 GLsizei h, GLenum format, GLenum type, void *pixels)
{
    if (w <= 0 || h <= 0)
        return;
    if (format == GL_DEPTH_COMPONENT || format == GL_STENCIL_INDEX ||
        format == GL_DEPTH_STENCIL) {
        read_depth_stencil(ctx, x, y, w, h, format, type, pixels);
        return;
    }
    /* ES guarantees RGBA/UNSIGNED_BYTE (normalized), RGBA/FLOAT (float),
     * RGBA_INTEGER/INT|UINT (integer). Fast path when the request already matches. */
    GLint comp_type = GL_UNSIGNED_NORMALIZED;
    GLenum att = ctx->app_read_fbo ? 0 : GL_COLOR_ATTACHMENT0;
    if (!att) {
        GLint rb = GL_COLOR_ATTACHMENT0;
        gl4a_es.glGetIntegerv(GL_READ_BUFFER, &rb);
        att = rb;
    }
    if (att != GL_NONE)
        gl4a_es.glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, att,
                                                      GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE,
                                                      &comp_type);
    if ((comp_type == GL_INT || comp_type == GL_UNSIGNED_INT) != gl4a_format_is_integer(format)) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glReadPixels: format %s and framebuffer type",
                       gl4a_enum_str(format));
        return;
    }
    GLenum rf = GL_RGBA, rt = GL_UNSIGNED_BYTE;
    GLint red_bits = 8;
    if (comp_type == GL_UNSIGNED_NORMALIZED && att != GL_NONE)
        gl4a_es.glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, att,
                                                      GL_FRAMEBUFFER_ATTACHMENT_RED_SIZE, &red_bits);
    if (comp_type == GL_UNSIGNED_NORMALIZED && red_bits == 10) {
        rt = GL_UNSIGNED_INT_2_10_10_10_REV; /* ES allows it for RGB10_A2: keeps 10 bits */
    } else if (comp_type == GL_FLOAT || comp_type == GL_SIGNED_NORMALIZED) {
        rt = GL_FLOAT;
    } else if (comp_type == GL_INT) {
        rf = GL_RGBA_INTEGER;
        rt = GL_INT;
    } else if (comp_type == GL_UNSIGNED_INT) {
        rf = GL_RGBA_INTEGER;
        rt = GL_UNSIGNED_INT;
    }
    bool direct = format == rf && type == rt;
    if (format == GL4A_ES_BGRA && type == GL_UNSIGNED_BYTE && rt == GL_UNSIGNED_BYTE &&
        gl4a_caps.read_format_bgra) {
        /* drivers only read BGRA from linear buffers */
        GLint encoding = GL_LINEAR;
        if (att != GL_NONE)
            gl4a_es.glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, att,
                                                          GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING,
                                                          &encoding);
        direct = encoding != GL_SRGB;
    }
    struct gl4a_buffer *pack_buffer = ctx->pixel_pack_buffer
                                      ? gl4a_buffer_get(ctx->pixel_pack_buffer, false) : NULL;
    if (direct && !ctx->pack.swap_bytes && !ctx->pack.skip_images &&
        !(pack_buffer && pack_buffer->mapped)) {
        gl4a_es.glReadPixels(x, y, w, h, format, type, pixels);
        return;
    }
    /* Read into a temporary RGBA buffer, then convert. */
    int tbpp = gl4a_pixel_bytes(rf, rt);
    void *tmp = malloc((size_t)w * h * tbpp);
    if (!tmp) {
        gl4a_set_error(ctx, GL_OUT_OF_MEMORY, "glReadPixels");
        return;
    }
    if (ctx->pixel_pack_buffer)
        gl4a_es.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    gl4a_es.glPixelStorei(GL_PACK_ALIGNMENT, 1);
    gl4a_es.glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    gl4a_es.glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    gl4a_es.glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    gl4a_es.glReadPixels(x, y, w, h, rf, rt, tmp);
    gl4a_es.glPixelStorei(GL_PACK_ALIGNMENT, ctx->pack.alignment);
    gl4a_es.glPixelStorei(GL_PACK_ROW_LENGTH, ctx->pack.row_length);
    gl4a_es.glPixelStorei(GL_PACK_SKIP_ROWS, ctx->pack.skip_rows);
    gl4a_es.glPixelStorei(GL_PACK_SKIP_PIXELS, ctx->pack.skip_pixels);
    deliver_pixels(ctx, tmp, rf, rt, w, h, format, type, pixels);
    if (ctx->pixel_pack_buffer)
        gl4a_es.glBindBuffer(GL_PIXEL_PACK_BUFFER, ctx->pixel_pack_buffer);
    free(tmp);
}

void GL4A_APIENTRY glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format,
                                GLenum type, void *pixels)
{
    GET_CTX();
    if (!read_format_valid(ctx, format, type))
        return;
    read_pixels(ctx, x, y, width, height, format, type, pixels);
}

/* The robust reads: buf_size bytes must hold the packed image. Negative: no limit. */
static bool pack_fits(struct gl4a_context *ctx, GLenum format, GLenum type, GLsizei w, GLsizei h,
                      GLsizei d, GLsizei buf_size, const char *what)
{
    if (buf_size < 0 || w <= 0 || h <= 0 || d <= 0)
        return true;
    struct gl4a_pixel_store ps = store_of(ctx, true);
    if (d == 1) {
        ps.image_height = 0;
        ps.skip_images = 0;
    }
    size_t row, image, total = 0;
    gl4a_image_layout(&ps, format, type, w, h, d, &row, &image, &total);
    if (total > (size_t)buf_size) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "%s: %zu bytes do not fit bufSize %d", what,
                       total, buf_size);
        return false;
    }
    return true;
}

void GL4A_APIENTRY glReadnPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format,
                                 GLenum type, GLsizei bufSize, void *data)
{
    GET_CTX();
    if (bufSize < 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glReadnPixels: negative bufSize");
        return;
    }
    if (!read_format_valid(ctx, format, type))
        return;
    if (!pack_fits(ctx, format, type, width, height, 1, bufSize, "glReadnPixels"))
        return;
    read_pixels(ctx, x, y, width, height, format, type, data);
}

/* Reads the region x,y,z w*h*d of a texture level. For cube maps either face is a
 * face target (z selects nothing) or face is 0 and z/d select faces, as in
 * glGetTextureSubImage. */
static void get_tex_region(struct gl4a_context *ctx, struct gl4a_texture *t, GLenum face,
                           GLint level, GLint x, GLint y, GLint z, GLsizei w, GLsizei h,
                           GLsizei d, GLenum format, GLenum type, void *pixels)
{
    if (!ctx->helper_fbo[0])
        gl4a_es.glGenFramebuffers(2, ctx->helper_fbo);
    GLint lw = GL4A_MAX(1, t->width >> level), lh = GL4A_MAX(1, t->height >> level);
    if (t->kind == GL4A_TEX_1D_AS_2D || t->kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY)
        lh = 1;
    bool layered = t->es_target == GL_TEXTURE_3D || t->es_target == GL_TEXTURE_2D_ARRAY ||
                   t->es_target == GL_TEXTURE_CUBE_MAP_ARRAY;
    bool faces = t->es_target == GL_TEXTURE_CUBE_MAP && !face;
    if (t->kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY) {
        /* desktop rows are ES layers */
        z = y;
        d = h;
        y = 0;
        h = 1;
    }
    GLenum att = GL_COLOR_ATTACHMENT0;
    if (t->fmt && (t->fmt->flags & GL4A_FMT_DEPTH))
        att = (t->fmt->flags & GL4A_FMT_STENCIL) ? GL_DEPTH_STENCIL_ATTACHMENT
                                                 : GL_DEPTH_ATTACHMENT;

    struct gl4a_pixel_store ps = store_of(ctx, true);
    size_t row, image, total;
    gl4a_image_layout(&ps, format, type, w, h, 1, &row, &image, &total);
    size_t layer_stride = t->kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY ? row
                          : (size_t)(ps.image_height > 0 ? ps.image_height : h) * row;

    GLint prev_read = 0;
    gl4a_es.glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);
    GLuint saved_app_read = ctx->app_read_fbo;
    gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, ctx->helper_fbo[0]);
    ctx->app_read_fbo = ctx->helper_fbo[0];
    for (GLint i = 0; i < d; i++) {
        GLint layer = z + i;
        GLenum tgt = faces ? GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer
                     : is_cube_face(face) ? face : GL_TEXTURE_2D;
        if (layered)
            gl4a_es.glFramebufferTextureLayer(GL_READ_FRAMEBUFFER, att, t->name, level, layer);
        else
            gl4a_es.glFramebufferTexture2D(GL_READ_FRAMEBUFFER, att, tgt, t->name, level);
        if (att == GL_COLOR_ATTACHMENT0)
            gl4a_es.glReadBuffer(GL_COLOR_ATTACHMENT0);
        GLenum st = gl4a_es.glCheckFramebufferStatus(GL_READ_FRAMEBUFFER);
        size_t skipped = layered && t->kind != GL4A_TEX_1D_ARRAY_AS_2D_ARRAY ? ps.skip_images : 0;
        uint8_t *dst = (uint8_t *)pixels + (i + skipped) * layer_stride;
        /* ES reads of sRGB framebuffers return linear values, GL returns what is stored */
        bool srgb = t->fmt && (t->fmt->flags & GL4A_FMT_SRGB);
        if ((st != GL_FRAMEBUFFER_COMPLETE || srgb) && att == GL_COLOR_ATTACHMENT0) {
            /* not color-renderable on ES (RGB9_E5, SNORM, RGB integer, ETC2/ASTC...):
             * fetch the texels with a shader instead */
            enum gl4a_fetch_kind kind = GL4A_FETCH_FLOAT;
            GLenum tf = GL_RGBA, tt = GL_FLOAT;
            if (t->fmt && (t->fmt->flags & GL4A_FMT_INTEGER)) {
                bool sgn = t->fmt->type == GL_BYTE || t->fmt->type == GL_SHORT || t->fmt->type == GL_INT;
                kind = sgn ? GL4A_FETCH_INT : GL4A_FETCH_UINT;
                tf = GL_RGBA_INTEGER;
                tt = sgn ? GL_INT : GL_UNSIGNED_INT;
            }
            float *texels = malloc((size_t)lw * lh * 16);
            bool ok = gl4a_fetch_texture(ctx, t->name, t->es_target, faces || is_cube_face(face) ? tgt : 0,
                                         level, layered ? layer : 0, lw, lh, kind, texels);
            if (ok && srgb) {
                /* the fetch decoded them; 8-bit values round-trip exactly */
                for (size_t n = 0; n < (size_t)lw * lh; n++)
                    for (int c = 0; c < 3; c++) {
                        float v = texels[n * 4 + c];
                        texels[n * 4 + c] = v <= 0.0031308f ? v * 12.92f
                                                            : 1.055f * powf(v, 1.0f / 2.4f) - 0.055f;
                    }
            }
            if (ok) {
                if (x || y || w != lw || h != lh) {
                    for (GLsizei r = 0; r < h; r++)
                        memmove(texels + (size_t)r * w * 4, texels + ((size_t)(y + r) * lw + x) * 4,
                                (size_t)w * 16);
                }
                deliver_pixels(ctx, texels, tf, tt, w, h, format, type, dst);
            }
            free(texels);
            if (!ok) {
                GL4A_WARN("glGetTexImage: cannot read %s (%s)", gl4a_enum_str(t->internalformat),
                          gl4a_enum_str(st));
                gl4a_set_error(ctx, GL_INVALID_OPERATION, "texture format not readable");
                break;
            }
            gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, ctx->helper_fbo[0]);
            continue;
        }
        read_pixels(ctx, x, y, w, h, format, type, dst);
    }
    gl4a_es.glFramebufferTexture2D(GL_READ_FRAMEBUFFER, att, GL_TEXTURE_2D, 0, 0);
    ctx->app_read_fbo = saved_app_read;
    gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, prev_read);
}

/* Size of a texture level as glGetTexImage sees it (cube maps: one face). */
static void level_extent(const struct gl4a_texture *t, GLint level, GLsizei *w, GLsizei *h,
                         GLsizei *d)
{
    *w = GL4A_MAX(1, t->width >> level);
    *h = GL4A_MAX(1, t->height >> level);
    *d = t->depth > 0 ? t->depth : 1;
    if (t->es_target == GL_TEXTURE_3D)
        *d = GL4A_MAX(1, t->depth >> level);
    else if (t->es_target != GL_TEXTURE_2D_ARRAY && t->es_target != GL_TEXTURE_CUBE_MAP_ARRAY)
        *d = 1;
    if (t->kind == GL4A_TEX_1D_AS_2D)
        *h = 1;
    if (t->kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY) {
        *h = t->height;
        *d = 1;
    }
}

static void get_tex_image(struct gl4a_context *ctx, GLenum target, GLint level, GLenum format,
                          GLenum type, GLsizei buf_size, void *pixels)
{
    struct gl4a_texture *t = bound_or_default(ctx, target);
    if (!t || !t->name) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glGetTexImage: no texture bound");
        return;
    }
    if (!transfer_valid(ctx, t->fmt, format, type, true, "glGetTexImage"))
        return;
    GLsizei w, h, d;
    level_extent(t, level, &w, &h, &d);
    if (!pack_fits(ctx, format, type, w, h, d, buf_size, "glGetnTexImage"))
        return;
    get_tex_region(ctx, t, is_cube_face(target) ? target : 0, level, 0, 0, 0, w, h, d, format,
                   type, pixels);
}

void GL4A_APIENTRY glGetTexImage(GLenum target, GLint level, GLenum format, GLenum type,
                                 void *pixels)
{
    GET_CTX();
    get_tex_image(ctx, target, level, format, type, -1, pixels);
}

void gl4a_get_texture_sub_image(struct gl4a_context *ctx, GLuint texture, GLint level, GLint x,
                                GLint y, GLint z, GLsizei w, GLsizei h, GLsizei d, GLenum format,
                                GLenum type, GLsizei buf_size, void *pixels)
{
    if (buf_size < 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glGetTextureImage: negative bufSize");
        return;
    }
    struct gl4a_texture *t = gl4a_texture_get(texture, false);
    if (!t || !t->target) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glGetTextureImage: bad texture %u", texture);
        return;
    }
    if (!transfer_valid(ctx, t->fmt, format, type, true, "glGetTextureImage"))
        return;
    if (w < 0) { /* whole level */
        level_extent(t, level, &w, &h, &d);
        if (t->es_target == GL_TEXTURE_CUBE_MAP)
            d = 6;
    }
    if (w == 0 || h == 0 || d == 0)
        return;
    if (!pack_fits(ctx, format, type, w, h, d, buf_size, "glGetTextureImage"))
        return;
    get_tex_region(ctx, t, 0, level, x, y, z, w, h, d, format, type, pixels);
}

void GL4A_APIENTRY glGetnTexImage(GLenum target, GLint level, GLenum format, GLenum type,
                                  GLsizei bufSize, void *pixels)
{
    GET_CTX();
    if (bufSize < 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glGetnTexImage: negative bufSize");
        return;
    }
    get_tex_image(ctx, target, level, format, type, bufSize, pixels);
}

void GL4A_APIENTRY glGetCompressedTexImage(GLenum target, GLint level, void *img)
{
    GET_CTX();
    GL4A_WARN_ONCE("glGetCompressedTexImage is not supported on OpenGL ES");
    gl4a_set_error(ctx, GL_INVALID_OPERATION, "glGetCompressedTexImage unsupported");
}

/* ------------------------------------------------------------ multi-bind / clears */

static GLenum image_layered(const struct gl4a_texture *t)
{
    return t && (t->es_target == GL_TEXTURE_2D_ARRAY || t->es_target == GL_TEXTURE_3D ||
                 t->es_target == GL_TEXTURE_CUBE_MAP || t->es_target == GL_TEXTURE_CUBE_MAP_ARRAY);
}

static bool es_image_format(GLenum f)
{
    switch (f) {
    case GL_RGBA32F: case GL_RGBA16F: case GL_R32F: case GL_RGBA8: case GL_RGBA8_SNORM:
    case GL_RGBA32I: case GL_RGBA16I: case GL_RGBA8I: case GL_R32I:
    case GL_RGBA32UI: case GL_RGBA16UI: case GL_RGBA8UI: case GL_R32UI:
        return true;
    }
    return false;
}

static int es_texel_bytes(GLenum f)
{
    switch (f) {
    case GL_R16F: case GL_RG8: case GL_R16I: case GL_R16UI: case GL_RG8I: case GL_RG8UI:
    case GL_RG8_SNORM:
        return 2;
    case GL_R8: case GL_R8I: case GL_R8UI: case GL_R8_SNORM:
        return 1;
    case GL_RG32F: case GL_RG32I: case GL_RG32UI: case GL_RGBA16F: case GL_RGBA16I:
    case GL_RGBA16UI: case GL4A_RGBA16_EXT: case GL4A_RGBA16_SNORM_EXT:
        return 8;
    case GL_RGBA32F: case GL_RGBA32I: case GL_RGBA32UI:
        return 16;
    }
    return 4;
}

/* Programs whose images GLSL ES cannot express rebind the unit with the format
 * their rewritten shader needs (see gl4a_program_before_draw); this is the
 * default: the application's format if ES has it, else an unsigned integer
 * format of the stored texel size (the shader then packs the texel itself). */
GLenum gl4a_image_es_format(GLenum format, GLuint texture)
{
    struct gl4a_texture *t = gl4a_texture_get(texture, false);
    const struct gl4a_format_info *fi = t && t->fmt ? t->fmt : gl4a_format_lookup(format);
    GLenum stored = fi ? fi->es : format;
    if (es_image_format(format) && es_texel_bytes(stored) == es_texel_bytes(format))
        return format;
    if (es_image_format(stored))
        return stored; /* e.g. r16f/r16 stored as r32f, rgba16 as rgba32f */
    switch (es_texel_bytes(stored)) {
    case 8: return GL_RGBA16UI;
    case 16: return GL_RGBA32UI;
    }
    return GL_R32UI;
}

void GL4A_APIENTRY glBindImageTexture(GLuint unit, GLuint texture, GLint level, GLboolean layered,
                                      GLint layer, GLenum access, GLenum format)
{
    GET_CTX();
    if (texture)
        make_es_immutable(ctx, gl4a_texture_get(texture, false));
    GLenum es = texture ? gl4a_image_es_format(format, texture) : GL_R32UI;
    if (unit < GL4A_MAX_IMAGE_UNITS)
        ctx->image_units[unit] = (struct gl4a_image_unit){ texture, level, layer, layered, access,
                                                           format, es };
    gl4a_es.glBindImageTexture(unit, texture, level, layered, layer, access, es);
    if (unit < GL4A_MAX_IMAGE_UNITS) {
        ctx->image_src[unit] = 0;
        for (int b = 0; b < GL4A_MAX_IMAGE_UNITS; b++)
            if (ctx->image_src[b] == unit + 1)
                ctx->image_src[b] = GL4A_IMAGE_SRC_STALE;
    }
}

void GL4A_APIENTRY glBindImageTextures(GLuint first, GLsizei count, const GLuint *textures)
{
    for (GLsizei i = 0; i < count; i++) {
        GLuint name = textures ? textures[i] : 0;
        struct gl4a_texture *t = gl4a_texture_get(name, false);
        GLenum fmt = t ? t->internalformat : GL_R8;
        glBindImageTexture(first + i, name, 0, image_layered(t), 0, GL_READ_WRITE, fmt);
    }
}

void GL4A_APIENTRY glBindSamplers(GLuint first, GLsizei count, const GLuint *samplers)
{
    GET_CTX();
    for (GLsizei i = 0; i < count; i++)
        gl4a_es.glBindSampler(first + i, samplers ? samplers[i] : 0);
}

static void clear_tex(struct gl4a_context *ctx, GLuint texture, GLint level, GLint x, GLint y,
                      GLint z, GLsizei w, GLsizei h, GLsizei d, GLenum format, GLenum type,
                      const void *data)
{
    struct gl4a_texture *t = gl4a_texture_get(texture, false);
    if (!t || !t->fmt) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glClearTexImage: undefined texture %u", texture);
        return;
    }
    if (t->fmt->flags & GL4A_FMT_COMPRESSED) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glClearTexImage on compressed texture");
        return;
    }
    if (w <= 0 || h <= 0 || d <= 0)
        return;
    int bpp = gl4a_pixel_bytes(format, type);
    if (!bpp) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glClearTexImage format/type");
        return;
    }
    size_t n = (size_t)w * h * d;
    uint8_t *buf = malloc(n * bpp);
    if (data)
        for (size_t i = 0; i < n; i++)
            memcpy(buf + i * bpp, data, bpp);
    else
        memset(buf, 0, n * bpp);
    /* Upload through the regular path with neutral unpack state. */
    __typeof__(ctx->unpack) saved = ctx->unpack;
    GLuint saved_pbo = ctx->pixel_unpack_buffer;
    memset(&ctx->unpack, 0, sizeof(ctx->unpack));
    ctx->unpack.alignment = 1;
    ctx->pixel_unpack_buffer = 0;
    es_unpack_reset(ctx);
    GLenum target = t->target;
    int slot = gl4a_tex_slot(target);
    GLuint prev = ctx->tex_bindings[ctx->active_unit][slot];
    glBindTexture(target, texture);
    if (target == GL_TEXTURE_CUBE_MAP) {
        for (GLsizei f = 0; f < d; f++)
            tex_image(ctx, GL_TEXTURE_CUBE_MAP_POSITIVE_X + z + f, ES_SUBIMAGE, level, 0, x, y, 0, w,
                      h, 1, format, type, buf);
    } else {
        tex_image(ctx, target, ES_SUBIMAGE, level, 0, x, y, z, w, h, d, format, type, buf);
    }
    glBindTexture(target, prev);
    ctx->unpack = saved;
    ctx->pixel_unpack_buffer = saved_pbo;
    es_unpack_restore(ctx);
    free(buf);
}

void GL4A_APIENTRY glClearTexImage(GLuint texture, GLint level, GLenum format, GLenum type,
                                   const void *data)
{
    GET_CTX();
    struct gl4a_texture *t = gl4a_texture_get(texture, false);
    if (!t) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glClearTexImage: bad texture %u", texture);
        return;
    }
    GLint w = GL4A_MAX(1, t->width >> level), h = GL4A_MAX(1, t->height >> level), d = t->depth;
    if (t->es_target == GL_TEXTURE_3D)
        d = GL4A_MAX(1, t->depth >> level);
    if (t->kind == GL4A_TEX_1D_AS_2D)
        h = 1;
    if (t->kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY)
        h = t->height, d = 1;
    if (t->target == GL_TEXTURE_CUBE_MAP)
        d = 6;
    clear_tex(ctx, texture, level, 0, 0, 0, w, h, d > 0 ? d : 1, format, type, data);
}

void GL4A_APIENTRY glClearTexSubImage(GLuint texture, GLint level, GLint xoffset, GLint yoffset,
                                      GLint zoffset, GLsizei width, GLsizei height, GLsizei depth,
                                      GLenum format, GLenum type, const void *data)
{
    GET_CTX();
    clear_tex(ctx, texture, level, xoffset, yoffset, zoffset, width, height, depth, format, type,
              data);
}

/* ------------------------------------------------------------ internal format queries */

static GLint component_type(const struct gl4a_format_info *f)
{
    if (f->flags & GL4A_FMT_INTEGER) {
        switch (f->type) {
        case GL_BYTE: case GL_SHORT: case GL_INT: return GL_INT;
        default: return GL_UNSIGNED_INT;
        }
    }
    if (f->flags & GL4A_FMT_DEPTH)
        return f->type == GL_FLOAT || f->type == GL_FLOAT_32_UNSIGNED_INT_24_8_REV
                   ? GL_FLOAT : GL_UNSIGNED_NORMALIZED;
    switch (f->type) {
    case GL_FLOAT: case GL_HALF_FLOAT: return GL_FLOAT;
    case GL_BYTE: case GL_SHORT: return GL_SIGNED_NORMALIZED;
    }
    return GL_UNSIGNED_NORMALIZED;
}

static bool internalformat_query(struct gl4a_context *ctx, GLenum target, GLenum ifmt,
                                 GLenum pname, GLint64 *out, GLsizei *n)
{
    const struct gl4a_format_info *f = gl4a_format_lookup(ifmt);
    *n = 1;
    bool renderable = f && !(f->flags & GL4A_FMT_COMPRESSED) && f->es != GL_RGB9_E5 &&
                      !(f->es == GL_RGB8_SNORM || f->es == GL_RGBA8_SNORM ||
                        f->es == GL_R8_SNORM || f->es == GL_RG8_SNORM);
    switch (pname) {
    case GL_INTERNALFORMAT_SUPPORTED: *out = f != NULL; return true;
    case GL_INTERNALFORMAT_PREFERRED: *out = f ? (GLint64)ifmt : GL_NONE; return true;
    case GL_TEXTURE_IMAGE_FORMAT: case GL_GET_TEXTURE_IMAGE_FORMAT: case GL_READ_PIXELS_FORMAT:
        *out = f && f->format ? (GLint64)f->base : GL_NONE;
        return true;
    case GL_TEXTURE_IMAGE_TYPE: case GL_GET_TEXTURE_IMAGE_TYPE: case GL_READ_PIXELS_TYPE:
        *out = f && f->type ? (GLint64)f->type : GL_NONE;
        return true;
    case GL_INTERNALFORMAT_RED_TYPE: case GL_INTERNALFORMAT_GREEN_TYPE:
    case GL_INTERNALFORMAT_BLUE_TYPE: case GL_INTERNALFORMAT_ALPHA_TYPE:
        *out = f && !(f->flags & GL4A_FMT_DEPTH) && !(f->flags & GL4A_FMT_STENCIL)
                   ? component_type(f) : GL_NONE;
        return true;
    case GL_INTERNALFORMAT_DEPTH_TYPE:
        *out = f && (f->flags & GL4A_FMT_DEPTH) ? component_type(f) : GL_NONE;
        return true;
    case GL_COLOR_RENDERABLE:
        *out = renderable && !(f->flags & (GL4A_FMT_DEPTH | GL4A_FMT_STENCIL));
        return true;
    case GL_DEPTH_RENDERABLE: *out = f && (f->flags & GL4A_FMT_DEPTH); return true;
    case GL_STENCIL_RENDERABLE: *out = f && (f->flags & GL4A_FMT_STENCIL); return true;
    case GL_FRAMEBUFFER_RENDERABLE: case GL_FRAMEBUFFER_BLEND:
        *out = renderable ? GL_FULL_SUPPORT : GL_NONE;
        return true;
    case GL_FILTER: case GL_MIPMAP: case GL_VERTEX_TEXTURE: case GL_FRAGMENT_TEXTURE:
    case GL_COMPUTE_TEXTURE: case GL_GEOMETRY_TEXTURE: case GL_TESS_CONTROL_TEXTURE:
    case GL_TESS_EVALUATION_TEXTURE: case GL_TEXTURE_VIEW: case GL_CLEAR_BUFFER:
    case GL_TEXTURE_SHADOW: case GL_TEXTURE_GATHER: case GL_TEXTURE_GATHER_SHADOW:
    case GL_SHADER_IMAGE_LOAD: case GL_SHADER_IMAGE_STORE: case GL_SHADER_IMAGE_ATOMIC:
        *out = f ? GL_FULL_SUPPORT : GL_NONE;
        return true;
    case GL_MAX_WIDTH: case GL_MAX_HEIGHT:
        *out = gl4a_caps.max_texture_size;
        return true;
    case GL_MAX_DEPTH: *out = target == GL_TEXTURE_3D ? 2048 : 1; return true;
    case GL_MAX_LAYERS: *out = 2048; return true;
    case GL_MAX_COMBINED_DIMENSIONS: *out = (GLint64)gl4a_caps.max_texture_size * gl4a_caps.max_texture_size; return true;
    case GL_TEXTURE_COMPRESSED: *out = f && (f->flags & GL4A_FMT_COMPRESSED) && f->block_w; return true;
    case GL_TEXTURE_COMPRESSED_BLOCK_WIDTH: *out = f ? f->block_w : 0; return true;
    case GL_TEXTURE_COMPRESSED_BLOCK_HEIGHT: *out = f ? f->block_h : 0; return true;
    case GL_TEXTURE_COMPRESSED_BLOCK_SIZE: *out = f ? f->block_bytes : 0; return true;
    case GL_COLOR_ENCODING:
        *out = f ? ((f->flags & GL4A_FMT_SRGB) ? GL_SRGB : GL_LINEAR) : GL_NONE;
        return true;
    case GL_INTERNALFORMAT_RED_SIZE: case GL_INTERNALFORMAT_GREEN_SIZE:
    case GL_INTERNALFORMAT_BLUE_SIZE: case GL_INTERNALFORMAT_ALPHA_SIZE: {
        if (!f || !f->format || (f->flags & (GL4A_FMT_DEPTH | GL4A_FMT_STENCIL))) {
            *out = 0;
            return true;
        }
        int comps = gl4a_format_components(f->base);
        int idx = pname - GL_INTERNALFORMAT_RED_SIZE;
        int bits = gl4a_type_is_packed(f->type) ? 8 : gl4a_type_bytes(f->type) * 8;
        int app = gl4a_format_app_bits(f, idx, NULL);
        if (app >= 0) {
            *out = app;
            return true;
        }
        if (f->es == GL_RGB10_A2 || f->es == GL_RGB10_A2UI)
            bits = idx == 3 ? 2 : 10;
        *out = idx < comps ? bits : 0;
        return true;
    }
    case GL_SAMPLES: case GL_NUM_SAMPLE_COUNTS:
        return false; /* answered by the driver */
    }
    return false;
}

void GL4A_APIENTRY glGetInternalformati64v(GLenum target, GLenum internalformat, GLenum pname,
                                           GLsizei count, GLint64 *params)
{
    GET_CTX();
    GLint64 v[16];
    GLsizei n = 0;
    if (internalformat_query(ctx, target, internalformat, pname, v, &n)) {
        for (GLsizei i = 0; i < n && i < count; i++)
            params[i] = v[i];
        return;
    }
    GLint iv[16] = { 0 };
    const struct gl4a_format_info *f = gl4a_format_lookup(internalformat);
    GLenum es_target = target == GL_TEXTURE_2D_MULTISAMPLE || target == GL_TEXTURE_2D_MULTISAMPLE_ARRAY
                           ? target : GL_RENDERBUFFER;
    gl4a_es.glGetInternalformativ(es_target, f ? f->es : internalformat, pname,
                                  count < 16 ? count : 16, iv);
    for (GLsizei i = 0; i < count && i < 16; i++)
        params[i] = iv[i];
}

void GL4A_APIENTRY glGetInternalformativ(GLenum target, GLenum internalformat, GLenum pname,
                                         GLsizei count, GLint *params)
{
    GET_CTX();
    GLint64 v[16];
    if (count > 16)
        count = 16;
    glGetInternalformati64v(target, internalformat, pname, count, v);
    for (GLsizei i = 0; i < count; i++)
        params[i] = (GLint)v[i];
}

/* ------------------------------------------------------------ copies between images */

static void map_copy_target(GLuint name, GLenum *target, GLint *y, GLint *z, GLsizei *h,
                            GLsizei *d)
{
    if (*target == GL_RENDERBUFFER)
        return;
    struct gl4a_texture *t = gl4a_texture_get(name, false);
    enum gl4a_tex_kind kind = t ? t->kind : GL4A_TEX_NATIVE;
    *target = gl4a_es_tex_target(*target);
    if (kind == GL4A_TEX_1D_ARRAY_AS_2D_ARRAY) {
        /* desktop rows are ES layers */
        *z = *y;
        *y = 0;
        if (d && h) {
            *d = *h;
            *h = 1;
        }
    }
}

/* The client form of a format whose texels a widened format can be copied to or from;
 * its bytes are the texel's. Returns the texel size, 0 for other formats. */
static int raw_form(GLenum internalformat, GLenum *format, GLenum *type)
{
    switch (internalformat) {
    case GL_R16F: *format = GL_RED; *type = GL_HALF_FLOAT; return 2;
    case GL_R16I: *format = GL_RED_INTEGER; *type = GL_SHORT; return 2;
    case GL_R16UI: *format = GL_RED_INTEGER; *type = GL_UNSIGNED_SHORT; return 2;
    case GL_RG8: *format = GL_RG; *type = GL_UNSIGNED_BYTE; return 2;
    case GL_RG8_SNORM: *format = GL_RG; *type = GL_BYTE; return 2;
    case GL_RG8I: *format = GL_RG_INTEGER; *type = GL_BYTE; return 2;
    case GL_RG8UI: *format = GL_RG_INTEGER; *type = GL_UNSIGNED_BYTE; return 2;
    case GL_RGB16F: *format = GL_RGB; *type = GL_HALF_FLOAT; return 6;
    case GL_RGB16I: *format = GL_RGB_INTEGER; *type = GL_SHORT; return 6;
    case GL_RGB16UI: *format = GL_RGB_INTEGER; *type = GL_UNSIGNED_SHORT; return 6;
    case GL_RGB32F: *format = GL_RGB; *type = GL_FLOAT; return 12;
    case GL_RGB32I: *format = GL_RGB_INTEGER; *type = GL_INT; return 12;
    case GL_RGB32UI: *format = GL_RGB_INTEGER; *type = GL_UNSIGNED_INT; return 12;
    }
    return 0;
}

/* Stored in a wider format than the application's (gl4a_format_resolve). */
static bool is_widened(const struct gl4a_texture *t)
{
    return t->fmt && ((t->fmt->gl == GL_R16F && t->fmt->es == GL_R32F) ||
                      (t->fmt->gl == GL_R16F && t->fmt->es == GL_RGBA16F) ||
                      (t->fmt->gl == GL_RGB16F && t->fmt->es == GL_RGBA16F) ||
                      (t->fmt->gl == GL_RGB32F && t->fmt->es == GL_RGBA32F));
}

/* R16F can be stored as R32F and RGB16F/RGB32F as RGBA (gl4a_format_resolve): the
 * driver then refuses copies from or to formats of the application's texel size, so
 * the texels travel through memory instead. */
static bool copy_widened(struct gl4a_context *ctx, GLuint src_name, GLenum src_target,
                         GLint src_level, GLint sx, GLint sy, GLint sz, GLuint dst_name,
                         GLenum dst_target, GLint dst_level, GLint dx, GLint dy, GLint dz,
                         GLsizei w, GLsizei h, GLsizei d);

static GLenum renderbuffer_internal_format(GLuint rb)
{
    GLint old = 0, fmt = 0;
    gl4a_es.glGetIntegerv(GL_RENDERBUFFER_BINDING, &old);
    gl4a_es.glBindRenderbuffer(GL_RENDERBUFFER, rb);
    gl4a_es.glGetRenderbufferParameteriv(GL_RENDERBUFFER, GL_RENDERBUFFER_INTERNAL_FORMAT, &fmt);
    gl4a_es.glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)old);
    return (GLenum)fmt;
}

/* A renderbuffer on one side of a widened copy: the driver copies it to or from a
 * texture of its own format, and that texture takes the memory path. */
static bool copy_widened_renderbuffer(struct gl4a_context *ctx, GLuint src_name,
                                      GLenum src_target, GLint src_level, GLint sx, GLint sy,
                                      GLint sz, GLuint dst_name, GLenum dst_target,
                                      GLint dst_level, GLint dx, GLint dy, GLint dz, GLsizei w,
                                      GLsizei h, GLsizei d)
{
    bool src_rb = src_target == GL_RENDERBUFFER;
    if (src_rb == (dst_target == GL_RENDERBUFFER) ||
        !gl4a_es.glIsRenderbuffer(src_rb ? src_name : dst_name) ||
        !gl4a_es.glIsTexture(src_rb ? dst_name : src_name))
        return false; /* the driver reports invalid objects */
    struct gl4a_texture *t = gl4a_texture_get(src_rb ? dst_name : src_name, false);
    GLenum f, type;
    GLenum rb_fmt = renderbuffer_internal_format(src_rb ? src_name : dst_name);
    if (!t || !is_widened(t) || !raw_form(rb_fmt, &f, &type))
        return false;
    GLuint tmp;
    glCreateTextures(GL_TEXTURE_2D, 1, &tmp);
    glTextureStorage2D(tmp, 1, rb_fmt, w, h);
    bool ok;
    if (src_rb) {
        gl4a_es.glCopyImageSubData(src_name, GL_RENDERBUFFER, 0, sx, sy, 0, tmp, GL_TEXTURE_2D, 0,
                                   0, 0, 0, w, h, 1);
        ok = copy_widened(ctx, tmp, GL_TEXTURE_2D, 0, 0, 0, 0, dst_name, dst_target, dst_level,
                          dx, dy, dz, w, h, 1);
    } else {
        ok = copy_widened(ctx, src_name, src_target, src_level, sx, sy, sz, tmp, GL_TEXTURE_2D, 0,
                          0, 0, 0, w, h, 1);
        if (ok)
            gl4a_es.glCopyImageSubData(tmp, GL_TEXTURE_2D, 0, 0, 0, 0, dst_name, GL_RENDERBUFFER,
                                       0, dx, dy, 0, w, h, 1);
    }
    glDeleteTextures(1, &tmp);
    return ok;
}

static bool copy_widened(struct gl4a_context *ctx, GLuint src_name, GLenum src_target,
                         GLint src_level, GLint sx, GLint sy, GLint sz, GLuint dst_name,
                         GLenum dst_target, GLint dst_level, GLint dx, GLint dy, GLint dz,
                         GLsizei w, GLsizei h, GLsizei d)
{
    if (src_target == GL_RENDERBUFFER || dst_target == GL_RENDERBUFFER)
        return copy_widened_renderbuffer(ctx, src_name, src_target, src_level, sx, sy, sz,
                                         dst_name, dst_target, dst_level, dx, dy, dz, w, h, d);
    struct gl4a_texture *st = gl4a_texture_get(src_name, false);
    struct gl4a_texture *dt = gl4a_texture_get(dst_name, false);
    GLenum sf, stype, df, dtype;
    if (!st || !dt || !st->fmt || !dt->fmt || is_widened(st) == is_widened(dt) ||
        !gl4a_es.glIsTexture(src_name) || !gl4a_es.glIsTexture(dst_name))
        return false; /* the driver reports invalid objects */
    int bytes = raw_form(st->internalformat, &sf, &stype);
    if (!bytes || raw_form(dt->internalformat, &df, &dtype) != bytes)
        return false;
    uint8_t *texels = malloc((size_t)w * h * d * bytes);
    if (!texels)
        return false;
    __typeof__(ctx->pack) pack = ctx->pack;
    __typeof__(ctx->unpack) unpack = ctx->unpack;
    GLuint pack_buffer = ctx->pixel_pack_buffer, unpack_buffer = ctx->pixel_unpack_buffer;
    static const GLenum store[] = {
        GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS, GL_PACK_IMAGE_HEIGHT,
        GL_PACK_SKIP_IMAGES, GL_PACK_SWAP_BYTES, GL_UNPACK_ROW_LENGTH, GL_UNPACK_SKIP_ROWS,
        GL_UNPACK_SKIP_PIXELS, GL_UNPACK_IMAGE_HEIGHT, GL_UNPACK_SKIP_IMAGES, GL_UNPACK_SWAP_BYTES,
    };
    for (size_t i = 0; i < sizeof(store) / sizeof(store[0]); i++)
        glPixelStorei(store[i], 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    gl4a_get_texture_sub_image(ctx, src_name, src_level, sx, sy, sz, w, h, d, sf, stype,
                               w * h * d * bytes, texels);
    if (dst_target == GL_TEXTURE_2D || dst_target == GL_TEXTURE_RECTANGLE)
        glTextureSubImage2D(dst_name, dst_level, dx, dy, w, h, df, dtype, texels);
    else
        glTextureSubImage3D(dst_name, dst_level, dx, dy, dz, w, h, d, df, dtype, texels);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, pack_buffer);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack_buffer);
    glPixelStorei(GL_PACK_ROW_LENGTH, pack.row_length);
    glPixelStorei(GL_PACK_SKIP_ROWS, pack.skip_rows);
    glPixelStorei(GL_PACK_SKIP_PIXELS, pack.skip_pixels);
    glPixelStorei(GL_PACK_IMAGE_HEIGHT, pack.image_height);
    glPixelStorei(GL_PACK_SKIP_IMAGES, pack.skip_images);
    glPixelStorei(GL_PACK_SWAP_BYTES, pack.swap_bytes);
    glPixelStorei(GL_PACK_ALIGNMENT, pack.alignment);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, unpack.row_length);
    glPixelStorei(GL_UNPACK_SKIP_ROWS, unpack.skip_rows);
    glPixelStorei(GL_UNPACK_SKIP_PIXELS, unpack.skip_pixels);
    glPixelStorei(GL_UNPACK_IMAGE_HEIGHT, unpack.image_height);
    glPixelStorei(GL_UNPACK_SKIP_IMAGES, unpack.skip_images);
    glPixelStorei(GL_UNPACK_SWAP_BYTES, unpack.swap_bytes);
    glPixelStorei(GL_UNPACK_ALIGNMENT, unpack.alignment);
    free(texels);
    return true;
}

void GL4A_APIENTRY glCopyImageSubData(GLuint srcName, GLenum srcTarget, GLint srcLevel, GLint srcX,
                                      GLint srcY, GLint srcZ, GLuint dstName, GLenum dstTarget,
                                      GLint dstLevel, GLint dstX, GLint dstY, GLint dstZ,
                                      GLsizei srcWidth, GLsizei srcHeight, GLsizei srcDepth)
{
    GET_CTX();
    if (!gl4a_es.glCopyImageSubData) {
        gl4a_missing_es("glCopyImageSubData");
        return;
    }
    if (copy_widened(ctx, srcName, srcTarget, srcLevel, srcX, srcY, srcZ, dstName, dstTarget,
                          dstLevel, dstX, dstY, dstZ, srcWidth, srcHeight, srcDepth))
        return;
    GLsizei h = srcHeight, d = srcDepth;
    GLsizei h2 = srcHeight, d2 = srcDepth;
    map_copy_target(srcName, &srcTarget, &srcY, &srcZ, &h, &d);
    map_copy_target(dstName, &dstTarget, &dstY, &dstZ, &h2, &d2);
    /* The region size follows the source layout. */
    gl4a_es.glCopyImageSubData(srcName, srcTarget, srcLevel, srcX, srcY, srcZ, dstName,
                               dstTarget, dstLevel, dstX, dstY, dstZ, srcWidth, h, d);
}

/* ------------------------------------------------------------ renderbuffers / layers */

static GLenum renderbuffer_format(GLenum ifmt)
{
    if (ifmt == GL_R16F)
        return GL_R16F; /* widened only for storage images, which renderbuffers are not */
    const struct gl4a_format_info *f = gl4a_format_resolve(ifmt, GL_RGBA, GL_UNSIGNED_BYTE);
    if (!f || (f->flags & GL4A_FMT_COMPRESSED))
        return ifmt;
    return f->es;
}

void GL4A_APIENTRY glRenderbufferStorage(GLenum target, GLenum internalformat, GLsizei width,
                                         GLsizei height)
{
    GET_CTX();
    gl4a_es.glRenderbufferStorage(target, renderbuffer_format(internalformat), width, height);
}

void GL4A_APIENTRY glRenderbufferStorageMultisample(GLenum target, GLsizei samples,
                                                    GLenum internalformat, GLsizei width,
                                                    GLsizei height)
{
    GET_CTX();
    if (samples > gl4a_caps.max_samples)
        samples = gl4a_caps.max_samples;
    gl4a_es.glRenderbufferStorageMultisample(target, samples, renderbuffer_format(internalformat),
                                             width, height);
}

void GL4A_APIENTRY glFramebufferTextureLayer(GLenum target, GLenum attachment, GLuint texture,
                                             GLint level, GLint layer)
{
    GET_CTX();
    struct gl4a_texture *t = gl4a_texture_get(texture, false);
    if (t && t->target == GL_TEXTURE_CUBE_MAP) {
        gl4a_es.glFramebufferTexture2D(target, attachment, GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer,
                                       texture, level);
        return;
    }
    gl4a_es.glFramebufferTextureLayer(target, attachment, texture, level, layer);
}
