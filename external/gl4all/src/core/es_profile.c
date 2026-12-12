/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* OpenGL ES contexts (GLX_EXT_create_context_es2_profile). Their commands go to
 * the ES driver unchanged (gl4a_dispatch.c), except the ones below: GL4ALL's
 * default framebuffer is a private framebuffer object, which ES programs must
 * see as framebuffer 0. */
#include "gl4a_internal.h"

/* Framebuffer-binding and default-buffer queries answered for the app; returns
 * false for every other pname. */
static bool es_special(struct gl4a_context *ctx, GLenum pname, GLint *v)
{
    switch (pname) {
    case GL_DRAW_FRAMEBUFFER_BINDING: *v = (GLint)ctx->app_draw_fbo; return true;
    case GL_READ_FRAMEBUFFER_BINDING: *v = (GLint)ctx->app_read_fbo; return true;
    case GL_DRAW_BUFFER0:
        if (ctx->app_draw_fbo)
            return false;
        *v = ctx->default_draw_buffers[0] == GL_NONE ? GL_NONE : GL_BACK;
        return true;
    case GL_READ_BUFFER:
        if (ctx->app_read_fbo)
            return false;
        *v = ctx->default_read_buffer == GL_NONE ? GL_NONE : GL_BACK;
        return true;
    default:
        if (pname > GL_DRAW_BUFFER0 && pname <= GL_DRAW_BUFFER15 && !ctx->app_draw_fbo) {
            *v = GL_NONE;
            return true;
        }
        return false;
    }
}

void GL4A_APIENTRY gl4a_esp_glGetIntegerv(GLenum pname, GLint *data)
{
    GET_CTX();
    if (!es_special(ctx, pname, data))
        gl4a_es.glGetIntegerv(pname, data);
}

void GL4A_APIENTRY gl4a_esp_glGetInteger64v(GLenum pname, GLint64 *data)
{
    GET_CTX();
    GLint v;
    if (es_special(ctx, pname, &v))
        *data = v;
    else
        gl4a_es.glGetInteger64v(pname, data);
}

void GL4A_APIENTRY gl4a_esp_glGetBooleanv(GLenum pname, GLboolean *data)
{
    GET_CTX();
    GLint v;
    if (es_special(ctx, pname, &v))
        *data = v != 0;
    else
        gl4a_es.glGetBooleanv(pname, data);
}

void GL4A_APIENTRY gl4a_esp_glGetFloatv(GLenum pname, GLfloat *data)
{
    GET_CTX();
    GLint v;
    if (es_special(ctx, pname, &v))
        *data = (GLfloat)v;
    else
        gl4a_es.glGetFloatv(pname, data);
}

/* The desktop implementations already map framebuffer 0 to the surface. */
void GL4A_APIENTRY gl4a_esp_glBindFramebuffer(GLenum target, GLuint framebuffer)
{
    glBindFramebuffer(target, framebuffer);
}

void GL4A_APIENTRY gl4a_esp_glDeleteFramebuffers(GLsizei n, const GLuint *framebuffers)
{
    glDeleteFramebuffers(n, framebuffers);
}

GLenum GL4A_APIENTRY gl4a_esp_glCheckFramebufferStatus(GLenum target)
{
    return glCheckFramebufferStatus(target);
}

void GL4A_APIENTRY gl4a_esp_glInvalidateFramebuffer(GLenum target, GLsizei n,
                                                    const GLenum *attachments)
{
    glInvalidateFramebuffer(target, n, attachments);
}

void GL4A_APIENTRY gl4a_esp_glInvalidateSubFramebuffer(GLenum target, GLsizei n,
                                                       const GLenum *attachments, GLint x, GLint y,
                                                       GLsizei width, GLsizei height)
{
    glInvalidateSubFramebuffer(target, n, attachments, x, y, width, height);
}

void GL4A_APIENTRY gl4a_esp_glBlitFramebuffer(GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1,
                                              GLint dstX0, GLint dstY0, GLint dstX1, GLint dstY1,
                                              GLbitfield mask, GLenum filter)
{
    glBlitFramebuffer(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0, dstX1, dstY1, mask, filter);
}

/* ES names the default color buffer GL_BACK in both commands. */
void GL4A_APIENTRY gl4a_esp_glDrawBuffers(GLsizei n, const GLenum *bufs)
{
    GET_CTX();
    if (!ctx->app_draw_fbo) {
        if (n != 1 || (bufs[0] != GL_BACK && bufs[0] != GL_NONE)) {
            gl4a_set_error(ctx, GL_INVALID_OPERATION, "glDrawBuffers on the default framebuffer");
            return;
        }
        glDrawBuffer(bufs[0]);
        return;
    }
    glDrawBuffers(n, bufs);
}

void GL4A_APIENTRY gl4a_esp_glReadBuffer(GLenum src)
{
    glReadBuffer(src);
}

void GL4A_APIENTRY gl4a_esp_glGetFramebufferAttachmentParameteriv(GLenum target, GLenum attachment,
                                                                  GLenum pname, GLint *params)
{
    GET_CTX();
    GLuint fbo = target == GL_READ_FRAMEBUFFER ? ctx->app_read_fbo : ctx->app_draw_fbo;
    if (!fbo && attachment == GL_BACK)
        attachment = GL_BACK_LEFT;
    glGetFramebufferAttachmentParameteriv(target, attachment, pname, params);
}

/* A multisampled default framebuffer is resolved before reading; the ES pack
 * state applies unchanged. */
void GL4A_APIENTRY gl4a_esp_glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height,
                                         GLenum format, GLenum type, void *pixels)
{
    GET_CTX();
    bool resolved = !ctx->app_read_fbo && gl4a_begin_resolved_read(ctx, x, y, width, height);
    gl4a_es.glReadPixels(x, y, width, height, format, type, pixels);
    if (resolved)
        gl4a_end_resolved_read(ctx);
}

void GL4A_APIENTRY gl4a_esp_glReadnPixels(GLint x, GLint y, GLsizei width, GLsizei height,
                                          GLenum format, GLenum type, GLsizei bufSize, void *data)
{
    GET_CTX();
    bool resolved = !ctx->app_read_fbo && gl4a_begin_resolved_read(ctx, x, y, width, height);
    if (gl4a_es.glReadnPixels)
        gl4a_es.glReadnPixels(x, y, width, height, format, type, bufSize, data);
    else
        gl4a_es.glReadPixels(x, y, width, height, format, type, data);
    if (resolved)
        gl4a_end_resolved_read(ctx);
}
