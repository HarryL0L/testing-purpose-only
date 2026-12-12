/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Framebuffer objects and the emulated default framebuffer.
 *
 * The app-visible framebuffer 0 is a private FBO per context (see context.c).
 * Every entry point that can observe framebuffer 0 translates here. */
#include "gl4a_internal.h"

static bool is_default_color_buffer(GLenum b)
{
    switch (b) {
    case GL_FRONT: case GL_BACK: case GL_LEFT: case GL_FRONT_LEFT: case GL_BACK_LEFT:
    case GL_FRONT_AND_BACK:
        return true;
    }
    return false;
}

void GL4A_APIENTRY glBindFramebuffer(GLenum target, GLuint framebuffer)
{
    GET_CTX();
    bool draw = target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER;
    bool read = target == GL_FRAMEBUFFER || target == GL_READ_FRAMEBUFFER;
    if (!draw && !read) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glBindFramebuffer(%s)", gl4a_enum_str(target));
        return;
    }
    if (draw) {
        ctx->app_draw_fbo = framebuffer;
        gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER,
                                  framebuffer ? framebuffer : ctx->draw_surface_fbo);
    }
    if (read) {
        ctx->app_read_fbo = framebuffer;
        gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER,
                                  framebuffer ? framebuffer : ctx->read_surface_fbo);
    }
}

void GL4A_APIENTRY glDeleteFramebuffers(GLsizei n, const GLuint *framebuffers)
{
    GET_CTX();
    gl4a_es.glDeleteFramebuffers(n, framebuffers);
    bool rebind = false;
    for (GLsizei i = 0; i < n; i++) {
        if (!framebuffers[i])
            continue;
        if (framebuffers[i] == ctx->app_draw_fbo) {
            ctx->app_draw_fbo = 0;
            rebind = true;
        }
        if (framebuffers[i] == ctx->app_read_fbo) {
            ctx->app_read_fbo = 0;
            rebind = true;
        }
    }
    if (rebind)
        gl4a_bind_default_fbos(ctx);
}

void GL4A_APIENTRY glDrawBuffers(GLsizei n, const GLenum *bufs)
{
    GET_CTX();
    if (ctx->app_draw_fbo) {
        gl4a_es.glDrawBuffers(n, bufs);
        return;
    }
    if (n < 0 || n > GL4A_MAX_DRAW_BUFFERS) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glDrawBuffers(n=%d)", n);
        return;
    }
    for (GLsizei i = 0; i < n; i++) {
        if (bufs[i] != GL_NONE && !is_default_color_buffer(bufs[i])) {
            gl4a_set_error(ctx, GL_INVALID_ENUM, "glDrawBuffers(%s) on default framebuffer",
                           gl4a_enum_str(bufs[i]));
            return;
        }
    }
    for (int i = 0; i < GL4A_MAX_DRAW_BUFFERS; i++)
        ctx->default_draw_buffers[i] = i < n ? bufs[i] : GL_NONE;
    gl4a_bind_default_fbos(ctx);
}

void GL4A_APIENTRY glDrawBuffer(GLenum buf)
{
    GET_CTX();
    if (ctx->app_draw_fbo) {
        if (buf != GL_NONE && (buf < GL_COLOR_ATTACHMENT0 || buf > GL_COLOR_ATTACHMENT31)) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "glDrawBuffer(%s) on an FBO",
                           gl4a_enum_str(buf));
            return;
        }
        /* ES requires attachment i at index i: pad with GL_NONE. */
        GLenum bufs[GL4A_MAX_DRAW_BUFFERS];
        GLsizei n = 1;
        bufs[0] = GL_NONE;
        if (buf != GL_NONE) {
            n = buf - GL_COLOR_ATTACHMENT0 + 1;
            if (n > GL4A_MAX_DRAW_BUFFERS) {
                gl4a_set_error(ctx, GL_INVALID_OPERATION, "draw buffer out of range");
                return;
            }
            for (GLsizei i = 0; i < n; i++)
                bufs[i] = GL_NONE;
            bufs[n - 1] = buf;
        }
        gl4a_es.glDrawBuffers(n, bufs);
        return;
    }
    glDrawBuffers(1, &buf);
}

void GL4A_APIENTRY glReadBuffer(GLenum src)
{
    GET_CTX();
    if (ctx->app_read_fbo) {
        gl4a_es.glReadBuffer(src);
        return;
    }
    if (src != GL_NONE && !is_default_color_buffer(src)) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glReadBuffer(%s) on default framebuffer",
                       gl4a_enum_str(src));
        return;
    }
    ctx->default_read_buffer = src;
    gl4a_es.glReadBuffer(src == GL_NONE ? GL_NONE : GL_COLOR_ATTACHMENT0);
}

static GLuint app_fbo_for(struct gl4a_context *ctx, GLenum target)
{
    return target == GL_READ_FRAMEBUFFER ? ctx->app_read_fbo : ctx->app_draw_fbo;
}

static GLenum default_attachment(GLenum a)
{
    switch (a) {
    case GL_FRONT: case GL_BACK: case GL_LEFT: case GL_FRONT_LEFT: case GL_BACK_LEFT:
    case GL_FRONT_AND_BACK: case GL_COLOR:
        return GL_COLOR_ATTACHMENT0;
    case GL_DEPTH:
        return GL_DEPTH_ATTACHMENT;
    case GL_STENCIL:
        return GL_STENCIL_ATTACHMENT;
    }
    return 0;
}

void GL4A_APIENTRY glGetFramebufferAttachmentParameteriv(GLenum target, GLenum attachment,
                                                         GLenum pname, GLint *params)
{
    GET_CTX();
    if (app_fbo_for(ctx, target)) {
        gl4a_es.glGetFramebufferAttachmentParameteriv(target, attachment, pname, params);
        return;
    }
    GLenum a = default_attachment(attachment);
    struct gl4a_surface *s = target == GL_READ_FRAMEBUFFER ? ctx->read_surface : ctx->draw_surface;
    if (!a || !s) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "invalid default framebuffer attachment %s",
                       gl4a_enum_str(attachment));
        return;
    }
    bool present = a == GL_COLOR_ATTACHMENT0 || (a == GL_DEPTH_ATTACHMENT && s->has_depth) ||
                   (a == GL_STENCIL_ATTACHMENT && s->has_stencil);
    switch (pname) {
    case GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE:
        *params = present ? GL_FRAMEBUFFER_DEFAULT : GL_NONE;
        return;
    case GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME:
        gl4a_set_error(ctx, GL_INVALID_ENUM, "object name of default framebuffer attachment");
        return;
    case GL_FRAMEBUFFER_ATTACHMENT_ALPHA_SIZE:
        if (a == GL_COLOR_ATTACHMENT0 && !s->has_alpha) {
            *params = 0;
            return;
        }
        break;
    case GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING:
        if (a == GL_COLOR_ATTACHMENT0) {
            *params = s->srgb ? GL_SRGB : GL_LINEAR;
            return;
        }
        break;
    }
    if (!present) {
        *params = 0;
        return;
    }
    gl4a_es.glGetFramebufferAttachmentParameteriv(target, a, pname, params);
}

static GLsizei map_attachments(struct gl4a_context *ctx, GLenum target, GLsizei n,
                               const GLenum *in, GLenum *out)
{
    if (app_fbo_for(ctx, target)) {
        for (GLsizei i = 0; i < n; i++)
            out[i] = in[i];
        return n;
    }
    GLsizei m = 0;
    for (GLsizei i = 0; i < n && m < 8; i++) {
        GLenum a = default_attachment(in[i]);
        if (a)
            out[m++] = a;
    }
    return m;
}

void GL4A_APIENTRY glInvalidateFramebuffer(GLenum target, GLsizei n, const GLenum *attachments)
{
    GET_CTX();
    GLenum tmp[8];
    if (n > 8 && !app_fbo_for(ctx, target))
        n = 8;
    if (app_fbo_for(ctx, target)) {
        gl4a_es.glInvalidateFramebuffer(target, n, attachments);
        return;
    }
    n = map_attachments(ctx, target, n, attachments, tmp);
    if (n)
        gl4a_es.glInvalidateFramebuffer(target, n, tmp);
}

void GL4A_APIENTRY glInvalidateSubFramebuffer(GLenum target, GLsizei n, const GLenum *attachments,
                                              GLint x, GLint y, GLsizei w, GLsizei h)
{
    GET_CTX();
    GLenum tmp[8];
    if (app_fbo_for(ctx, target)) {
        gl4a_es.glInvalidateSubFramebuffer(target, n, attachments, x, y, w, h);
        return;
    }
    n = map_attachments(ctx, target, n > 8 ? 8 : n, attachments, tmp);
    if (n)
        gl4a_es.glInvalidateSubFramebuffer(target, n, tmp, x, y, w, h);
}

GLenum GL4A_APIENTRY glCheckFramebufferStatus(GLenum target)
{
    GET_CTX(0);
    GLenum t = target == GL_FRAMEBUFFER ? GL_DRAW_FRAMEBUFFER : target;
    if (!app_fbo_for(ctx, t)) {
        struct gl4a_surface *s = t == GL_READ_FRAMEBUFFER ? ctx->read_surface : ctx->draw_surface;
        return s ? GL_FRAMEBUFFER_COMPLETE : GL_FRAMEBUFFER_UNDEFINED;
    }
    return gl4a_es.glCheckFramebufferStatus(target);
}

void GL4A_APIENTRY glGetFramebufferParameteriv(GLenum target, GLenum pname, GLint *params)
{
    GET_CTX();
    if (!app_fbo_for(ctx, target)) {
        struct gl4a_surface *s = target == GL_READ_FRAMEBUFFER ? ctx->read_surface : ctx->draw_surface;
        switch (pname) {
        case GL_DOUBLEBUFFER: *params = s && s->double_buffered; return;
        case GL_STEREO: *params = 0; return;
        case GL_SAMPLES: *params = s ? s->samples : 0; return;
        case GL_SAMPLE_BUFFERS: *params = s && s->samples ? 1 : 0; return;
        }
    }
    gl4a_es.glGetFramebufferParameteriv(target, pname, params);
}

/* ---------------------------------------------------- texture attachments */

void GL4A_APIENTRY glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget,
                                          GLuint texture, GLint level)
{
    GET_CTX();
    if (textarget == GL_TEXTURE_RECTANGLE || textarget == GL_TEXTURE_1D)
        textarget = GL_TEXTURE_2D;
    gl4a_es.glFramebufferTexture2D(target, attachment, textarget, texture, level);
}

void GL4A_APIENTRY glFramebufferTexture1D(GLenum target, GLenum attachment, GLenum textarget,
                                          GLuint texture, GLint level)
{
    GET_CTX();
    if (texture && textarget != GL_TEXTURE_1D) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glFramebufferTexture1D(%s)",
                       gl4a_enum_str(textarget));
        return;
    }
    gl4a_es.glFramebufferTexture2D(target, attachment, GL_TEXTURE_2D, texture, level);
}

void GL4A_APIENTRY glFramebufferTexture3D(GLenum target, GLenum attachment, GLenum textarget,
                                          GLuint texture, GLint level, GLint zoffset)
{
    GET_CTX();
    gl4a_es.glFramebufferTextureLayer(target, attachment, texture, level, zoffset);
}

void GL4A_APIENTRY glFramebufferTexture(GLenum target, GLenum attachment, GLuint texture,
                                        GLint level)
{
    GET_CTX();
    if (gl4a_es.glFramebufferTexture) {
        gl4a_es.glFramebufferTexture(target, attachment, texture, level);
        return;
    }
    /* No layered attachments (ES 3.1 without EXT_geometry_shader): non-layered textures
     * can still be attached through the 2D path. */
    struct gl4a_texture *t = gl4a_texture_get(texture, false);
    GLenum es_target = t ? t->es_target : GL_TEXTURE_2D;
    if (es_target == GL_TEXTURE_2D || es_target == GL_TEXTURE_2D_MULTISAMPLE)
        gl4a_es.glFramebufferTexture2D(target, attachment, es_target, texture, level);
    else
        gl4a_missing_es("glFramebufferTexture (layered)");
}

/* ---------------------------------------------------- multisample resolves */

bool gl4a_begin_resolved_read(struct gl4a_context *ctx, GLint x, GLint y, GLsizei w, GLsizei h)
{
    struct gl4a_surface *s = ctx->read_surface;
    if (ctx->app_read_fbo || !s || !s->samples || w <= 0 || h <= 0)
        return false;
    if (!ctx->resolve_fbo)
        gl4a_es.glGenFramebuffers(1, &ctx->resolve_fbo);
    if (!ctx->resolve_tex || ctx->resolve_w != s->width || ctx->resolve_h != s->height) {
        GLint prev_tex = 0;
        gl4a_es.glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
        if (ctx->resolve_tex)
            gl4a_es.glDeleteTextures(1, &ctx->resolve_tex);
        gl4a_es.glGenTextures(1, &ctx->resolve_tex);
        gl4a_es.glBindTexture(GL_TEXTURE_2D, ctx->resolve_tex);
        gl4a_es.glTexStorage2D(GL_TEXTURE_2D, 1, s->srgb ? GL4A_ES_SRGB8_ALPHA8 : GL_RGBA8,
                               s->width, s->height);
        gl4a_es.glBindTexture(GL_TEXTURE_2D, prev_tex);
        ctx->resolve_w = s->width;
        ctx->resolve_h = s->height;
        GLint prev_draw = 0;
        gl4a_es.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
        gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ctx->resolve_fbo);
        gl4a_es.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                       ctx->resolve_tex, 0);
        gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prev_draw);
    }
    GLint prev_draw = 0;
    gl4a_es.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
    GLboolean scissor = gl4a_es.glIsEnabled(GL_SCISSOR_TEST);
    if (scissor)
        gl4a_es.glDisable(GL_SCISSOR_TEST);
    gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, ctx->resolve_fbo);
    /* multisample resolves require identical source and destination rectangles */
    gl4a_es.glBlitFramebuffer(x, y, x + w, y + h, x, y, x + w, y + h, GL_COLOR_BUFFER_BIT,
                              GL_NEAREST);
    if (scissor)
        gl4a_es.glEnable(GL_SCISSOR_TEST);
    gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prev_draw);
    gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, ctx->resolve_fbo);
    gl4a_es.glReadBuffer(GL_COLOR_ATTACHMENT0);
    return true;
}

void gl4a_end_resolved_read(struct gl4a_context *ctx)
{
    gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, ctx->read_surface_fbo);
}
