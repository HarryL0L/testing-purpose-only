/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Compatibility profile: glBitmap, glDrawPixels, glCopyPixels and glPixelZoom.
 * Each draws a window-aligned rectangle at the raster position, textured with
 * the image, through a small internal program: per-fragment operations (depth,
 * stencil, blending, scissor) apply as for any other drawing. Both commands are
 * recorded into display lists with their image (fonts are lists of bitmaps). */
#include "compat/compat.h"
#include "core/pixels.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { DL_BITMAP = GL4A_DL_CUSTOM, DL_DRAW_PIXELS };

static const char pix_vs[] =
    "#version 300 es\n"
    "layout(location = 0) in vec2 a_pos;\nlayout(location = 1) in vec2 a_tc;\n"
    "uniform float u_z;\nout vec2 v_tc;\n"
    "void main() { v_tc = a_tc; gl_Position = vec4(a_pos, u_z, 1.0); }\n";
static const char pix_fs[] =
    "#version 300 es\nprecision highp float;\n"
    "uniform highp sampler2D u_tex;\nuniform int u_mode;\nuniform vec4 u_color;\n"
    "in vec2 v_tc;\nlayout(location = 0) out vec4 o;\n"
    "void main() {\n"
    "  vec4 t = texture(u_tex, v_tc);\n"
    "  if (u_mode == 0) { if (t.r < 0.5) discard; o = u_color; } else o = t;\n"
    "}\n";

static bool pix_init(struct gl4a_compat *cs)
{
    if (cs->pix_prog)
        return true;
    GLuint vs = gl4a_es.glCreateShader(GL_VERTEX_SHADER);
    GLuint fs = gl4a_es.glCreateShader(GL_FRAGMENT_SHADER);
    const char *v = pix_vs, *f = pix_fs;
    gl4a_es.glShaderSource(vs, 1, &v, NULL);
    gl4a_es.glShaderSource(fs, 1, &f, NULL);
    gl4a_es.glCompileShader(vs);
    gl4a_es.glCompileShader(fs);
    GLuint p = gl4a_es.glCreateProgram();
    gl4a_es.glAttachShader(p, vs);
    gl4a_es.glAttachShader(p, fs);
    gl4a_es.glLinkProgram(p);
    gl4a_es.glDeleteShader(vs);
    gl4a_es.glDeleteShader(fs);
    GLint ok = 0;
    gl4a_es.glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        GL4A_ERROR("glBitmap/glDrawPixels program failed to link");
        gl4a_es.glDeleteProgram(p);
        return false;
    }
    cs->pix_prog = p;
    cs->pix_loc_mode = gl4a_es.glGetUniformLocation(p, "u_mode");
    cs->pix_loc_color = gl4a_es.glGetUniformLocation(p, "u_color");
    cs->pix_loc_z = gl4a_es.glGetUniformLocation(p, "u_z");
    gl4a_es.glGenVertexArrays(1, &cs->pix_vao);
    gl4a_es.glGenBuffers(1, &cs->pix_vbo);
    gl4a_es.glGenTextures(1, &cs->pix_tex);
    return true;
}

/* Draws the w x h image (R8 bitmap mask, mode 0, or RGBA8, mode 1) with its lower
 * left corner at window position (x, y), scaled by zx, zy. */
static void draw_image(struct gl4a_context *ctx, int mode, const uint8_t *img, int w, int h,
                       float x, float y, float zx, float zy)
{
    struct gl4a_compat *cs = ctx->compat;
    if (w <= 0 || h <= 0 || !pix_init(cs))
        return;
    GLint vp[4];
    GLfloat dr[2];
    glGetIntegerv(GL_VIEWPORT, vp);
    glGetFloatv(GL_DEPTH_RANGE, dr);
    if (vp[2] <= 0 || vp[3] <= 0)
        return;
    float x0 = 2.0f * (x - vp[0]) / vp[2] - 1.0f, y0 = 2.0f * (y - vp[1]) / vp[3] - 1.0f;
    float x1 = 2.0f * (x + w * zx - vp[0]) / vp[2] - 1.0f;
    float y1 = 2.0f * (y + h * zy - vp[1]) / vp[3] - 1.0f;
    float span = dr[1] - dr[0];
    float z = span != 0 ? 2.0f * (cs->raster_pos[2] - dr[0]) / span - 1.0f : 0.0f;
    const float quad[16] = { x0, y0, 0, 0, x1, y0, 1, 0, x0, y1, 0, 1, x1, y1, 1, 1 };

    /* save what is changed */
    GLint vao = 0, tex = 0, sampler = 0, unit = 0;
    gl4a_es.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    gl4a_es.glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
    gl4a_es.glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    gl4a_es.glGetIntegerv(GL_SAMPLER_BINDING, &sampler);
    GLboolean cull = gl4a_es.glIsEnabled(GL_CULL_FACE);

    gl4a_es.glBindTexture(GL_TEXTURE_2D, cs->pix_tex);
    if (sampler)
        gl4a_es.glBindSampler(unit - GL_TEXTURE0, 0);
    if (ctx->pixel_unpack_buffer)
        gl4a_es.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    gl4a_es.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    gl4a_es.glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    gl4a_es.glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    gl4a_es.glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    gl4a_es.glTexImage2D(GL_TEXTURE_2D, 0, mode ? GL_RGBA8 : GL_R8, w, h, 0,
                         mode ? GL_RGBA : GL_RED, GL_UNSIGNED_BYTE, img);
    gl4a_es.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gl4a_es.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    gl4a_es.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    gl4a_es.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    gl4a_es.glUseProgram(cs->pix_prog);
    gl4a_es.glUniform1i(gl4a_es.glGetUniformLocation(cs->pix_prog, "u_tex"), unit - GL_TEXTURE0);
    gl4a_es.glUniform1i(cs->pix_loc_mode, mode);
    gl4a_es.glUniform4fv(cs->pix_loc_color, 1, cs->raster_color);
    gl4a_es.glUniform1f(cs->pix_loc_z, z < -1 ? -1 : z > 1 ? 1 : z);
    gl4a_es.glBindVertexArray(cs->pix_vao);
    gl4a_es.glBindBuffer(GL_ARRAY_BUFFER, cs->pix_vbo);
    gl4a_es.glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STREAM_DRAW);
    gl4a_es.glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 16, NULL);
    gl4a_es.glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 16, (const void *)8);
    gl4a_es.glEnableVertexAttribArray(0);
    gl4a_es.glEnableVertexAttribArray(1);
    if (cull)
        gl4a_es.glDisable(GL_CULL_FACE);
    gl4a_es.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    /* restore */
    if (cull)
        gl4a_es.glEnable(GL_CULL_FACE);
    gl4a_es.glBindBuffer(GL_ARRAY_BUFFER, ctx->array_buffer);
    gl4a_es.glBindVertexArray(vao);
    gl4a_es.glUseProgram(ctx->es_program);
    gl4a_es.glBindTexture(GL_TEXTURE_2D, tex);
    if (sampler)
        gl4a_es.glBindSampler(unit - GL_TEXTURE0, sampler);
    if (ctx->pixel_unpack_buffer)
        gl4a_es.glBindBuffer(GL_PIXEL_UNPACK_BUFFER, ctx->pixel_unpack_buffer);
    gl4a_es.glPixelStorei(GL_UNPACK_ALIGNMENT, ctx->unpack.alignment);
    gl4a_es.glPixelStorei(GL_UNPACK_ROW_LENGTH, ctx->unpack.row_length);
    gl4a_es.glPixelStorei(GL_UNPACK_SKIP_ROWS, ctx->unpack.skip_rows);
    gl4a_es.glPixelStorei(GL_UNPACK_SKIP_PIXELS, ctx->unpack.skip_pixels);
}

static struct gl4a_pixel_store unpack_store(struct gl4a_context *ctx)
{
    struct gl4a_pixel_store ps;
    ps.row_length = ctx->unpack.row_length;
    ps.image_height = 0;
    ps.skip_rows = ctx->unpack.skip_rows;
    ps.skip_pixels = ctx->unpack.skip_pixels;
    ps.skip_images = 0;
    ps.alignment = ctx->unpack.alignment;
    ps.swap_bytes = ctx->unpack.swap_bytes;
    ps.lsb_first = ctx->unpack.lsb_first;
    return ps;
}

/* client memory or pixel unpack buffer contents */
static const uint8_t *source(struct gl4a_context *ctx, const void *p, size_t size, bool *mapped)
{
    *mapped = false;
    if (!ctx->pixel_unpack_buffer)
        return p;
    const uint8_t *m = gl4a_map_buffer_for_read(ctx, GL_PIXEL_UNPACK_BUFFER, (GLintptr)p,
                                                (GLsizeiptr)size);
    *mapped = m != NULL;
    return m;
}

/* ------------------------------------------------------------ glBitmap */

static void bitmap_mask(struct gl4a_context *ctx, int w, int h, float xo, float yo, float xm,
                        float ym, const uint8_t *mask)
{
    struct gl4a_compat *cs = ctx->compat;
    if (!cs->raster_valid)
        return;
    if (mask && w > 0 && h > 0)
        draw_image(ctx, 0, mask, w, h, floorf(cs->raster_pos[0] - xo),
                   floorf(cs->raster_pos[1] - yo), 1, 1);
    cs->raster_pos[0] += xm;
    cs->raster_pos[1] += ym;
}

void GL4A_APIENTRY glBitmap(GLsizei w, GLsizei h, GLfloat xorig, GLfloat yorig, GLfloat xmove,
                            GLfloat ymove, const GLubyte *bitmap)
{
    COMPAT_CTX();
    if (w < 0 || h < 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glBitmap(%d, %d)", w, h);
        return;
    }
    /* unpack the bits into one byte per pixel */
    uint8_t *mask = NULL;
    if (w > 0 && h > 0 && (bitmap || ctx->pixel_unpack_buffer)) {
        struct gl4a_pixel_store ps = unpack_store(ctx);
        int rl = ps.row_length > 0 ? ps.row_length : w;
        int a = ps.alignment > 0 ? ps.alignment : 1;
        size_t row = (((size_t)rl + 7) / 8 + a - 1) / a * a;
        size_t total = row * (ps.skip_rows + h);
        bool mapped;
        const uint8_t *src = source(ctx, bitmap, total, &mapped);
        if (src) {
            mask = malloc((size_t)w * h);
            for (int y = 0; y < h; y++) {
                const uint8_t *r = src + row * (ps.skip_rows + y);
                for (int x = 0; x < w; x++) {
                    int b = ps.skip_pixels + x;
                    int bit = ps.lsb_first ? (r[b >> 3] >> (b & 7)) & 1
                                           : (r[b >> 3] >> (7 - (b & 7))) & 1;
                    mask[y * w + x] = bit ? 255 : 0;
                }
            }
            if (mapped)
                gl4a_unmap_buffer_internal(ctx, GL_PIXEL_UNPACK_BUFFER);
        }
    }
    if (ctx->list_mode) {
        size_t n = mask ? (size_t)w * h : 0;
        uint32_t *o = gl4a_dl_alloc(ctx, 1 + 6 + (unsigned)((n + 3) / 4));
        if (o) {
            o[0] = DL_BITMAP | ((1 + 6 + (unsigned)((n + 3) / 4)) << 16);
            o[1] = mask ? w : 0;
            o[2] = mask ? h : 0;
            memcpy(o + 3, &xorig, 4);
            memcpy(o + 4, &yorig, 4);
            memcpy(o + 5, &xmove, 4);
            memcpy(o + 6, &ymove, 4);
            if (n)
                memcpy(o + 7, mask, n);
        }
        if (ctx->list_mode == GL_COMPILE) {
            free(mask);
            return;
        }
    }
    bitmap_mask(ctx, w, h, xorig, yorig, xmove, ymove, mask);
    free(mask);
}

/* ------------------------------------------------------------ glDrawPixels */

void GL4A_APIENTRY glPixelZoom(GLfloat x, GLfloat y)
{
    COMPAT_CTX();
    cs->zoom[0] = x;
    cs->zoom[1] = y;
}

static void draw_rgba(struct gl4a_context *ctx, int w, int h, const uint8_t *rgba)
{
    struct gl4a_compat *cs = ctx->compat;
    if (!cs->raster_valid)
        return;
    draw_image(ctx, 1, rgba, w, h, cs->raster_pos[0], cs->raster_pos[1], cs->zoom[0],
               cs->zoom[1]);
}

void GL4A_APIENTRY glDrawPixels(GLsizei w, GLsizei h, GLenum format, GLenum type,
                                const void *pixels)
{
    COMPAT_CTX();
    if (w < 0 || h < 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glDrawPixels(%d, %d)", w, h);
        return;
    }
    if (format == GL_DEPTH_COMPONENT || format == GL_STENCIL_INDEX ||
        format == GL_DEPTH_STENCIL || format == GL_COLOR_INDEX) {
        GL4A_WARN_ONCE("glDrawPixels(%s) is not supported", gl4a_enum_str(format));
        return;
    }
    if (!w || !h)
        return;
    struct gl4a_pixel_store ps = unpack_store(ctx);
    size_t row, image, total;
    size_t off = gl4a_image_layout(&ps, format, type, w, h, 1, &row, &image, &total);
    if (!gl4a_pixel_bytes(format, type)) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glDrawPixels %s/%s", gl4a_enum_str(format),
                       gl4a_enum_str(type));
        return;
    }
    bool mapped;
    const uint8_t *src = source(ctx, pixels, total, &mapped);
    if (!src)
        return;
    uint8_t *rgba = malloc((size_t)w * h * 4);
    struct gl4a_image si = { (void *)(src + off), format, type, row, image, ps.swap_bytes };
    struct gl4a_image di = { rgba, GL_RGBA, GL_UNSIGNED_BYTE, (size_t)w * 4, (size_t)w * h * 4,
                             false };
    bool ok = gl4a_convert_image(&si, &di, w, h, 1);
    if (mapped)
        gl4a_unmap_buffer_internal(ctx, GL_PIXEL_UNPACK_BUFFER);
    if (!ok) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glDrawPixels %s/%s", gl4a_enum_str(format),
                       gl4a_enum_str(type));
        free(rgba);
        return;
    }
    if (ctx->list_mode) {
        unsigned words = 3 + (unsigned)w * h;
        uint32_t *o = gl4a_dl_alloc(ctx, words);
        if (o) {
            o[0] = DL_DRAW_PIXELS | (words << 16);
            o[1] = w;
            o[2] = h;
            memcpy(o + 3, rgba, (size_t)w * h * 4);
        }
        if (ctx->list_mode == GL_COMPILE) {
            free(rgba);
            return;
        }
    }
    draw_rgba(ctx, w, h, rgba);
    free(rgba);
}

void GL4A_APIENTRY glCopyPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum type)
{
    COMPAT_CTX();
    if (type != GL_COLOR) {
        GL4A_WARN_ONCE("glCopyPixels(%s) is not supported", gl4a_enum_str(type));
        return;
    }
    if (w <= 0 || h <= 0)
        return;
    uint8_t *rgba = malloc((size_t)w * h * 4);
    GLint pack_buffer = 0;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack_buffer);
    if (pack_buffer)
        glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glPixelStorei(GL_PACK_ALIGNMENT, ctx->pack.alignment);
    if (pack_buffer)
        glBindBuffer(GL_PIXEL_PACK_BUFFER, pack_buffer);
    draw_rgba(ctx, w, h, rgba);
    free(rgba);
}

/* pixel transfer and maps: accepted, the identity transfer is used */
void GL4A_APIENTRY glPixelTransferf(GLenum pname, GLfloat param)
{
    COMPAT_CTX();
    GL4A_WARN_ONCE("glPixelTransfer is not supported");
}

void GL4A_APIENTRY glPixelTransferi(GLenum pname, GLint param)
{
    glPixelTransferf(pname, (GLfloat)param);
}

/* ------------------------------------------------------------ display-list replay */

void gl4a_dl_custom(unsigned id, const uint32_t *a, unsigned words)
{
    struct gl4a_context *ctx = gl4a_current;
    if (!ctx || !ctx->compat)
        return;
    switch (id) {
    case DL_BITMAP: {
        float f[4];
        memcpy(f, a + 2, 16);
        int w = a[0], h = a[1];
        bitmap_mask(ctx, w, h, f[0], f[1], f[2], f[3], w && h ? (const uint8_t *)(a + 6) : NULL);
        break;
    }
    case DL_DRAW_PIXELS:
        draw_rgba(ctx, a[0], a[1], (const uint8_t *)(a + 2));
        break;
    }
    (void)words;
}
