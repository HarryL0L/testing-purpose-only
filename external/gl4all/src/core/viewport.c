/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Viewports, scissor boxes and depth ranges, including viewport arrays.
 *
 * With OES/NV_viewport_array everything maps to the driver. Without it (but with
 * geometry shaders), GL4ALL keeps 16 viewports and emulates the arrays for
 * programs whose geometry shader writes gl_ViewportIndex: for their draws the
 * driver viewport becomes the bounding box of all viewports (depth range [0, 1],
 * no scissor test), the geometry shader maps each vertex from its viewport into
 * that box, and the fragment shader discards fragments outside the viewport and
 * scissor box of the primitive. All other draws use viewport 0 natively. */
#include "gl4a_internal.h"

#include <math.h>

bool gl4a_viewports_emulated(void)
{
    return !gl4a_caps.viewport_array && gl4a_caps.geometry_shader;
}

static GLdouble clamp01(GLdouble v)
{
    return v < 0 ? 0 : v > 1 ? 1 : v;
}

void gl4a_viewport_init(struct gl4a_context *ctx, GLsizei w, GLsizei h)
{
    for (int i = 0; i < GL4A_MAX_VIEWPORTS; i++) {
        ctx->viewports[i][0] = ctx->viewports[i][1] = 0;
        ctx->viewports[i][2] = (GLfloat)w;
        ctx->viewports[i][3] = (GLfloat)h;
        ctx->scissors[i][0] = ctx->scissors[i][1] = 0;
        ctx->scissors[i][2] = w;
        ctx->scissors[i][3] = h;
        ctx->depth_ranges[i][0] = 0.0;
        ctx->depth_ranges[i][1] = 1.0;
    }
    ctx->vp_version++;
}

void gl4a_viewport_restore(struct gl4a_context *ctx)
{
    if (GL4A_LIKELY(!ctx->vp_active))
        return;
    ctx->vp_active = false;
    const GLfloat *v = ctx->viewports[0];
    gl4a_es.glViewport((GLint)v[0], (GLint)v[1], (GLsizei)v[2], (GLsizei)v[3]);
    gl4a_es.glDepthRangef((GLfloat)ctx->depth_range[0], (GLfloat)ctx->depth_range[1]);
    const GLint *s = ctx->scissors[0];
    gl4a_es.glScissor(s[0], s[1], s[2], s[3]);
    if (ctx->scissor_mask & 1)
        gl4a_es.glEnable(GL_SCISSOR_TEST);
}

static void bounding_box(struct gl4a_context *ctx, GLint box[4])
{
    GLfloat x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    for (int i = 0; i < GL4A_MAX_VIEWPORTS; i++) {
        const GLfloat *v = ctx->viewports[i];
        x0 = fminf(x0, v[0]);
        y0 = fminf(y0, v[1]);
        x1 = fmaxf(x1, v[0] + v[2]);
        y1 = fmaxf(y1, v[1] + v[3]);
    }
    box[0] = (GLint)floorf(x0);
    box[1] = (GLint)floorf(y0);
    box[2] = (GLint)ceilf(x1) - box[0];
    box[3] = (GLint)ceilf(y1) - box[1];
    if (box[2] > gl4a_caps.max_viewport_dims[0])
        box[2] = gl4a_caps.max_viewport_dims[0];
    if (box[3] > gl4a_caps.max_viewport_dims[1])
        box[3] = gl4a_caps.max_viewport_dims[1];
    if (box[2] < 1)
        box[2] = 1;
    if (box[3] < 1)
        box[3] = 1;
}

void gl4a_viewport_activate(struct gl4a_context *ctx)
{
    if (ctx->vp_active)
        return;
    ctx->vp_active = true;
    GLint box[4];
    bounding_box(ctx, box);
    gl4a_es.glViewport(box[0], box[1], box[2], box[3]);
    gl4a_es.glDepthRangef(0.0f, 1.0f);
    if (ctx->scissor_mask & 1)
        gl4a_es.glDisable(GL_SCISSOR_TEST);
}

void gl4a_viewport_uniforms(struct gl4a_context *ctx, GLfloat xform[][4], GLfloat depth[][2],
                            GLfloat rect[][4])
{
    GLint box[4];
    bounding_box(ctx, box);
    GLfloat bx = (GLfloat)box[0], by = (GLfloat)box[1], bw = (GLfloat)box[2], bh = (GLfloat)box[3];
    for (int i = 0; i < GL4A_MAX_VIEWPORTS; i++) {
        const GLfloat *v = ctx->viewports[i];
        /* x_box_ndc = x_ndc * w / bw + (2 (x - bx) + w - bw) / bw, same for y */
        xform[i][0] = v[2] / bw;
        xform[i][1] = (2.0f * (v[0] - bx) + v[2] - bw) / bw;
        xform[i][2] = v[3] / bh;
        xform[i][3] = (2.0f * (v[1] - by) + v[3] - bh) / bh;
        /* z_ndc' = z_ndc (f - n) + (n + f - 1) maps [-1, 1] onto [2n - 1, 2f - 1] */
        GLdouble n = ctx->depth_ranges[i][0], f = ctx->depth_ranges[i][1];
        depth[i][0] = (GLfloat)(f - n);
        depth[i][1] = (GLfloat)(n + f - 1.0);
        GLfloat x0 = v[0], y0 = v[1], x1 = v[0] + v[2], y1 = v[1] + v[3];
        if (ctx->scissor_mask & (1u << i)) {
            const GLint *s = ctx->scissors[i];
            x0 = fmaxf(x0, (GLfloat)s[0]);
            y0 = fmaxf(y0, (GLfloat)s[1]);
            x1 = fminf(x1, (GLfloat)(s[0] + s[2]));
            y1 = fminf(y1, (GLfloat)(s[1] + s[3]));
        }
        rect[i][0] = x0;
        rect[i][1] = y0;
        rect[i][2] = x1;
        rect[i][3] = y1;
    }
}

/* ------------------------------------------------------------ entry points */

static bool check_index(struct gl4a_context *ctx, GLuint first, GLsizei count, const char *fn)
{
    GLuint max = gl4a_caps.viewport_array || gl4a_viewports_emulated() ? GL4A_MAX_VIEWPORTS : 1;
    if (count < 0 || first + (GLuint)count > max) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "%s(first %u, count %d)", fn, first, count);
        return false;
    }
    return true;
}

static void set_viewport(struct gl4a_context *ctx, GLuint i, GLfloat x, GLfloat y, GLfloat w,
                         GLfloat h)
{
    if (w < 0 || h < 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "viewport %u size %g x %g", i, w, h);
        return;
    }
    gl4a_viewport_restore(ctx);
    w = fminf(w, (GLfloat)gl4a_caps.max_viewport_dims[0]);
    h = fminf(h, (GLfloat)gl4a_caps.max_viewport_dims[1]);
    ctx->viewports[i][0] = x;
    ctx->viewports[i][1] = y;
    ctx->viewports[i][2] = w;
    ctx->viewports[i][3] = h;
    ctx->vp_version++;
    if (gl4a_caps.viewport_array && gl4a_es.glViewportIndexedfOES)
        gl4a_es.glViewportIndexedfOES(i, x, y, w, h);
    else if (i == 0)
        gl4a_es.glViewport((GLint)x, (GLint)y, (GLsizei)w, (GLsizei)h);
}

static void set_scissor(struct gl4a_context *ctx, GLuint i, GLint x, GLint y, GLsizei w, GLsizei h)
{
    if (w < 0 || h < 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "scissor %u size %d x %d", i, w, h);
        return;
    }
    gl4a_viewport_restore(ctx);
    ctx->scissors[i][0] = x;
    ctx->scissors[i][1] = y;
    ctx->scissors[i][2] = w;
    ctx->scissors[i][3] = h;
    ctx->vp_version++;
    if (gl4a_caps.viewport_array && gl4a_es.glScissorIndexedOES)
        gl4a_es.glScissorIndexedOES(i, x, y, w, h);
    else if (i == 0)
        gl4a_es.glScissor(x, y, w, h);
}

static void set_depth_range(struct gl4a_context *ctx, GLuint i, GLdouble n, GLdouble f)
{
    gl4a_viewport_restore(ctx);
    n = clamp01(n);
    f = clamp01(f);
    ctx->depth_ranges[i][0] = n;
    ctx->depth_ranges[i][1] = f;
    if (i == 0) {
        ctx->depth_range[0] = n;
        ctx->depth_range[1] = f;
    }
    ctx->vp_version++;
    if (gl4a_caps.viewport_array && gl4a_es.glDepthRangeIndexedfOES)
        gl4a_es.glDepthRangeIndexedfOES(i, (GLfloat)n, (GLfloat)f);
    else if (i == 0)
        gl4a_es.glDepthRangef((GLfloat)n, (GLfloat)f);
}

void GL4A_APIENTRY glViewport(GLint x, GLint y, GLsizei w, GLsizei h)
{
    GET_CTX();
    if (gl4a_caps.viewport_array || gl4a_viewports_emulated()) {
        for (GLuint i = 0; i < GL4A_MAX_VIEWPORTS; i++)
            set_viewport(ctx, i, (GLfloat)x, (GLfloat)y, (GLfloat)w, (GLfloat)h);
    } else {
        set_viewport(ctx, 0, (GLfloat)x, (GLfloat)y, (GLfloat)w, (GLfloat)h);
    }
}

void GL4A_APIENTRY glScissor(GLint x, GLint y, GLsizei w, GLsizei h)
{
    GET_CTX();
    if (gl4a_caps.viewport_array || gl4a_viewports_emulated()) {
        for (GLuint i = 0; i < GL4A_MAX_VIEWPORTS; i++)
            set_scissor(ctx, i, x, y, w, h);
    } else {
        set_scissor(ctx, 0, x, y, w, h);
    }
}

void GL4A_APIENTRY glDepthRange(GLdouble n, GLdouble f)
{
    GET_CTX();
    if (gl4a_caps.viewport_array || gl4a_viewports_emulated()) {
        for (GLuint i = 0; i < GL4A_MAX_VIEWPORTS; i++)
            set_depth_range(ctx, i, n, f);
    } else {
        set_depth_range(ctx, 0, n, f);
    }
}

void GL4A_APIENTRY glDepthRangef(GLfloat n, GLfloat f)
{
    glDepthRange(n, f);
}

void GL4A_APIENTRY glViewportIndexedf(GLuint index, GLfloat x, GLfloat y, GLfloat w, GLfloat h)
{
    GET_CTX();
    if (check_index(ctx, index, 1, "glViewportIndexedf"))
        set_viewport(ctx, index, x, y, w, h);
}

void GL4A_APIENTRY glViewportIndexedfv(GLuint index, const GLfloat *v)
{
    glViewportIndexedf(index, v[0], v[1], v[2], v[3]);
}

void GL4A_APIENTRY glViewportArrayv(GLuint first, GLsizei count, const GLfloat *v)
{
    GET_CTX();
    if (!check_index(ctx, first, count, "glViewportArrayv"))
        return;
    for (GLsizei i = 0; i < count; i++)
        set_viewport(ctx, first + i, v[4 * i], v[4 * i + 1], v[4 * i + 2], v[4 * i + 3]);
}

void GL4A_APIENTRY glScissorIndexed(GLuint index, GLint left, GLint bottom, GLsizei width,
                                    GLsizei height)
{
    GET_CTX();
    if (check_index(ctx, index, 1, "glScissorIndexed"))
        set_scissor(ctx, index, left, bottom, width, height);
}

void GL4A_APIENTRY glScissorIndexedv(GLuint index, const GLint *v)
{
    glScissorIndexed(index, v[0], v[1], v[2], v[3]);
}

void GL4A_APIENTRY glScissorArrayv(GLuint first, GLsizei count, const GLint *v)
{
    GET_CTX();
    if (!check_index(ctx, first, count, "glScissorArrayv"))
        return;
    for (GLsizei i = 0; i < count; i++)
        set_scissor(ctx, first + i, v[4 * i], v[4 * i + 1], v[4 * i + 2], v[4 * i + 3]);
}

void GL4A_APIENTRY glDepthRangeArrayv(GLuint first, GLsizei count, const GLdouble *v)
{
    GET_CTX();
    if (!check_index(ctx, first, count, "glDepthRangeArrayv"))
        return;
    for (GLsizei i = 0; i < count; i++)
        set_depth_range(ctx, first + i, v[2 * i], v[2 * i + 1]);
}

void GL4A_APIENTRY glDepthRangeIndexed(GLuint index, GLdouble n, GLdouble f)
{
    GET_CTX();
    if (check_index(ctx, index, 1, "glDepthRangeIndexed"))
        set_depth_range(ctx, index, n, f);
}

/* Operations affected by the scissor test need the index-0 state back. */
void GL4A_APIENTRY glBlitFramebuffer(GLint sx0, GLint sy0, GLint sx1, GLint sy1, GLint dx0,
                                     GLint dy0, GLint dx1, GLint dy1, GLbitfield mask,
                                     GLenum filter)
{
    GET_CTX();
    gl4a_viewport_restore(ctx);
    gl4a_es.glBlitFramebuffer(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, mask, filter);
}

void GL4A_APIENTRY glClearBufferiv(GLenum buffer, GLint drawbuffer, const GLint *value)
{
    GET_CTX();
    if (gl4a_conditional_skip(ctx))
        return;
    gl4a_viewport_restore(ctx);
    gl4a_es.glClearBufferiv(buffer, drawbuffer, value);
}

void GL4A_APIENTRY glClearBufferuiv(GLenum buffer, GLint drawbuffer, const GLuint *value)
{
    GET_CTX();
    if (gl4a_conditional_skip(ctx))
        return;
    gl4a_viewport_restore(ctx);
    gl4a_es.glClearBufferuiv(buffer, drawbuffer, value);
}

void GL4A_APIENTRY glClearBufferfi(GLenum buffer, GLint drawbuffer, GLfloat depth, GLint stencil)
{
    GET_CTX();
    if (gl4a_conditional_skip(ctx))
        return;
    gl4a_viewport_restore(ctx);
    gl4a_es.glClearBufferfi(buffer, drawbuffer, depth, stencil);
}

/* GL_ARB_viewport_array also lists the NV double-precision names */
void GL4A_APIENTRY glDepthRangeArraydvNV(GLuint first, GLsizei count, const GLdouble *v)
{
    glDepthRangeArrayv(first, count, v);
}

void GL4A_APIENTRY glDepthRangeIndexeddNV(GLuint index, GLdouble n, GLdouble f)
{
    glDepthRangeIndexed(index, n, f);
}
