/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* GL 4.5 direct state access (ARB_direct_state_access): every command binds the
 * named object to a binding point, runs the bind-to-edit command and restores the
 * previous binding. Buffers use GL_COPY_WRITE_BUFFER (no other state depends on it);
 * textures the active unit's binding of the texture's target. */
#include "gl4a_internal.h"
#include "pixels.h"

#include <string.h>

/* ------------------------------------------------------------ helpers */

static GLint get_int(GLenum pname)
{
    GLint v = 0;
    glGetIntegerv(pname, &v);
    return v;
}

/* Buffers: GL_COPY_WRITE_BUFFER is only read by glCopyBufferSubData. */
#define WITH_BUFFER(buf, body)                                                             \
    do {                                                                                   \
        GLuint saved_ = ctx->copy_write_buffer;                                            \
        glBindBuffer(GL_COPY_WRITE_BUFFER, (buf));                                         \
        body;                                                                              \
        glBindBuffer(GL_COPY_WRITE_BUFFER, saved_);                                        \
    } while (0)

static struct gl4a_texture *named_texture(struct gl4a_context *ctx, GLuint texture,
                                          const char *fn)
{
    struct gl4a_texture *t = gl4a_texture_get(texture, false);
    if (!t || !t->target) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "%s: %u is not a texture", fn, texture);
        return NULL;
    }
    return t;
}

#define WITH_TEXTURE(texture, fn, body)                                                    \
    do {                                                                                   \
        struct gl4a_texture *t = named_texture(ctx, (texture), fn);                        \
        if (!t)                                                                            \
            return;                                                                        \
        GLenum target = t->target;                                                         \
        int slot_ = gl4a_tex_slot(target);                                                 \
        GLuint saved_ = ctx->tex_bindings[ctx->active_unit][slot_];                        \
        if (saved_ != (texture))                                                           \
            glBindTexture(target, (texture));                                              \
        body;                                                                              \
        if (saved_ != (texture))                                                           \
            glBindTexture(target, saved_);                                                 \
    } while (0)

/* Framebuffer 0 names the default framebuffer, as in the bind-to-edit commands. */
#define WITH_DRAW_FBO(fbo, body)                                                           \
    do {                                                                                   \
        GLuint saved_ = ctx->app_draw_fbo;                                                 \
        if (saved_ != (fbo))                                                               \
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (fbo));                                 \
        body;                                                                              \
        if (saved_ != (fbo))                                                               \
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, saved_);                                \
    } while (0)

#define WITH_READ_FBO(fbo, body)                                                           \
    do {                                                                                   \
        GLuint saved_ = ctx->app_read_fbo;                                                 \
        if (saved_ != (fbo))                                                               \
            glBindFramebuffer(GL_READ_FRAMEBUFFER, (fbo));                                 \
        body;                                                                              \
        if (saved_ != (fbo))                                                               \
            glBindFramebuffer(GL_READ_FRAMEBUFFER, saved_);                                \
    } while (0)

#define WITH_RENDERBUFFER(rb, body)                                                        \
    do {                                                                                   \
        GLuint saved_ = (GLuint)get_int(GL_RENDERBUFFER_BINDING);                          \
        glBindRenderbuffer(GL_RENDERBUFFER, (rb));                                         \
        body;                                                                              \
        glBindRenderbuffer(GL_RENDERBUFFER, saved_);                                       \
    } while (0)

#define WITH_VAO(vao, body)                                                                \
    do {                                                                                   \
        GLuint saved_ = (GLuint)get_int(GL_VERTEX_ARRAY_BINDING);                          \
        if (saved_ != (vao))                                                               \
            glBindVertexArray(vao);                                                        \
        body;                                                                              \
        if (saved_ != (vao))                                                               \
            glBindVertexArray(saved_);                                                     \
    } while (0)

#define WITH_XFB(xfb, body)                                                                \
    do {                                                                                   \
        GLuint saved_ = (GLuint)get_int(GL_TRANSFORM_FEEDBACK_BINDING);                    \
        if (saved_ != (xfb))                                                               \
            glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, (xfb));                         \
        body;                                                                              \
        if (saved_ != (xfb))                                                               \
            glBindTransformFeedback(GL_TRANSFORM_FEEDBACK, saved_);                        \
    } while (0)

/* ------------------------------------------------------------ object creation */

void GL4A_APIENTRY glCreateBuffers(GLsizei n, GLuint *buffers)
{
    GET_CTX();
    glGenBuffers(n, buffers);
    for (GLsizei i = 0; i < n; i++)
        WITH_BUFFER(buffers[i], (void)0);
}

void GL4A_APIENTRY glCreateTextures(GLenum target, GLsizei n, GLuint *textures)
{
    GET_CTX();
    if (gl4a_tex_slot(target) < 0 || (target >= GL_TEXTURE_CUBE_MAP_POSITIVE_X &&
                                      target <= GL_TEXTURE_CUBE_MAP_NEGATIVE_Z)) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glCreateTextures(%s)", gl4a_enum_str(target));
        return;
    }
    glGenTextures(n, textures);
    int slot = gl4a_tex_slot(target);
    GLuint saved = ctx->tex_bindings[ctx->active_unit][slot];
    for (GLsizei i = 0; i < n; i++)
        glBindTexture(target, textures[i]);
    glBindTexture(target, saved);
}

void GL4A_APIENTRY glCreateFramebuffers(GLsizei n, GLuint *framebuffers)
{
    GET_CTX();
    glGenFramebuffers(n, framebuffers);
    for (GLsizei i = 0; i < n; i++)
        WITH_DRAW_FBO(framebuffers[i], (void)0);
}

void GL4A_APIENTRY glCreateRenderbuffers(GLsizei n, GLuint *renderbuffers)
{
    GET_CTX();
    glGenRenderbuffers(n, renderbuffers);
    for (GLsizei i = 0; i < n; i++)
        WITH_RENDERBUFFER(renderbuffers[i], (void)0);
}

void GL4A_APIENTRY glCreateVertexArrays(GLsizei n, GLuint *arrays)
{
    GET_CTX();
    glGenVertexArrays(n, arrays);
    for (GLsizei i = 0; i < n; i++)
        WITH_VAO(arrays[i], (void)0);
}

void GL4A_APIENTRY glCreateTransformFeedbacks(GLsizei n, GLuint *ids)
{
    GET_CTX();
    glGenTransformFeedbacks(n, ids);
    for (GLsizei i = 0; i < n; i++)
        WITH_XFB(ids[i], (void)0);
}

void GL4A_APIENTRY glCreateSamplers(GLsizei n, GLuint *samplers)
{
    GET_CTX();
    glGenSamplers(n, samplers);
}

void GL4A_APIENTRY glCreateProgramPipelines(GLsizei n, GLuint *pipelines)
{
    GET_CTX();
    glGenProgramPipelines(n, pipelines);
    GLuint saved = ctx->program_pipeline;
    for (GLsizei i = 0; i < n; i++)
        glBindProgramPipeline(pipelines[i]);
    glBindProgramPipeline(saved);
}

void GL4A_APIENTRY glCreateQueries(GLenum target, GLsizei n, GLuint *ids)
{
    GET_CTX();
    switch (target) {
    case GL_SAMPLES_PASSED: case GL_ANY_SAMPLES_PASSED: case GL_ANY_SAMPLES_PASSED_CONSERVATIVE:
    case GL_TIME_ELAPSED: case GL_TIMESTAMP: case GL_PRIMITIVES_GENERATED:
    case GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN:
        break;
    default:
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glCreateQueries: target %s", gl4a_enum_str(target));
        return;
    }
    /* ES creates query objects on first use; the names are all GL needs here */
    glGenQueries(n, ids);
}

/* ------------------------------------------------------------ buffers */

void GL4A_APIENTRY glNamedBufferStorage(GLuint buffer, GLsizeiptr size, const void *data,
                                        GLbitfield flags)
{
    GET_CTX();
    WITH_BUFFER(buffer, glBufferStorage(GL_COPY_WRITE_BUFFER, size, data, flags));
}

void GL4A_APIENTRY glNamedBufferData(GLuint buffer, GLsizeiptr size, const void *data,
                                     GLenum usage)
{
    GET_CTX();
    WITH_BUFFER(buffer, glBufferData(GL_COPY_WRITE_BUFFER, size, data, usage));
}

void GL4A_APIENTRY glNamedBufferSubData(GLuint buffer, GLintptr offset, GLsizeiptr size,
                                        const void *data)
{
    GET_CTX();
    WITH_BUFFER(buffer, glBufferSubData(GL_COPY_WRITE_BUFFER, offset, size, data));
}

void GL4A_APIENTRY glCopyNamedBufferSubData(GLuint readBuffer, GLuint writeBuffer,
                                            GLintptr readOffset, GLintptr writeOffset,
                                            GLsizeiptr size)
{
    GET_CTX();
    GLuint saved_read = ctx->copy_read_buffer;
    glBindBuffer(GL_COPY_READ_BUFFER, readBuffer);
    WITH_BUFFER(writeBuffer, glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER,
                                                 readOffset, writeOffset, size));
    glBindBuffer(GL_COPY_READ_BUFFER, saved_read);
}

void GL4A_APIENTRY glClearNamedBufferData(GLuint buffer, GLenum internalformat, GLenum format,
                                          GLenum type, const void *data)
{
    GET_CTX();
    WITH_BUFFER(buffer, glClearBufferData(GL_COPY_WRITE_BUFFER, internalformat, format, type, data));
}

void GL4A_APIENTRY glClearNamedBufferSubData(GLuint buffer, GLenum internalformat,
                                             GLintptr offset, GLsizeiptr size, GLenum format,
                                             GLenum type, const void *data)
{
    GET_CTX();
    WITH_BUFFER(buffer, glClearBufferSubData(GL_COPY_WRITE_BUFFER, internalformat, offset, size,
                                             format, type, data));
}

void *GL4A_APIENTRY glMapNamedBuffer(GLuint buffer, GLenum access)
{
    GET_CTX(NULL);
    void *p = NULL;
    WITH_BUFFER(buffer, p = glMapBuffer(GL_COPY_WRITE_BUFFER, access));
    return p;
}

void *GL4A_APIENTRY glMapNamedBufferRange(GLuint buffer, GLintptr offset, GLsizeiptr length,
                                          GLbitfield access)
{
    GET_CTX(NULL);
    void *p = NULL;
    WITH_BUFFER(buffer, p = glMapBufferRange(GL_COPY_WRITE_BUFFER, offset, length, access));
    return p;
}

GLboolean GL4A_APIENTRY glUnmapNamedBuffer(GLuint buffer)
{
    GET_CTX(GL_FALSE);
    GLboolean r = GL_FALSE;
    WITH_BUFFER(buffer, r = glUnmapBuffer(GL_COPY_WRITE_BUFFER));
    return r;
}

void GL4A_APIENTRY glFlushMappedNamedBufferRange(GLuint buffer, GLintptr offset,
                                                 GLsizeiptr length)
{
    GET_CTX();
    WITH_BUFFER(buffer, glFlushMappedBufferRange(GL_COPY_WRITE_BUFFER, offset, length));
}

void GL4A_APIENTRY glGetNamedBufferParameteriv(GLuint buffer, GLenum pname, GLint *params)
{
    GET_CTX();
    WITH_BUFFER(buffer, glGetBufferParameteriv(GL_COPY_WRITE_BUFFER, pname, params));
}

void GL4A_APIENTRY glGetNamedBufferParameteri64v(GLuint buffer, GLenum pname, GLint64 *params)
{
    GET_CTX();
    WITH_BUFFER(buffer, glGetBufferParameteri64v(GL_COPY_WRITE_BUFFER, pname, params));
}

void GL4A_APIENTRY glGetNamedBufferPointerv(GLuint buffer, GLenum pname, void **params)
{
    GET_CTX();
    WITH_BUFFER(buffer, glGetBufferPointerv(GL_COPY_WRITE_BUFFER, pname, params));
}

void GL4A_APIENTRY glGetNamedBufferSubData(GLuint buffer, GLintptr offset, GLsizeiptr size,
                                           void *data)
{
    GET_CTX();
    WITH_BUFFER(buffer, glGetBufferSubData(GL_COPY_WRITE_BUFFER, offset, size, data));
}

/* ------------------------------------------------------------ framebuffers */

void GL4A_APIENTRY glNamedFramebufferRenderbuffer(GLuint framebuffer, GLenum attachment,
                                                  GLenum renderbuffertarget, GLuint renderbuffer)
{
    GET_CTX();
    WITH_DRAW_FBO(framebuffer, glFramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, attachment,
                                                         renderbuffertarget, renderbuffer));
}

void GL4A_APIENTRY glNamedFramebufferParameteri(GLuint framebuffer, GLenum pname, GLint param)
{
    GET_CTX();
    WITH_DRAW_FBO(framebuffer, glFramebufferParameteri(GL_DRAW_FRAMEBUFFER, pname, param));
}

void GL4A_APIENTRY glNamedFramebufferTexture(GLuint framebuffer, GLenum attachment,
                                             GLuint texture, GLint level)
{
    GET_CTX();
    WITH_DRAW_FBO(framebuffer, glFramebufferTexture(GL_DRAW_FRAMEBUFFER, attachment, texture, level));
}

void GL4A_APIENTRY glNamedFramebufferTextureLayer(GLuint framebuffer, GLenum attachment,
                                                  GLuint texture, GLint level, GLint layer)
{
    GET_CTX();
    struct gl4a_texture *t = texture ? gl4a_texture_get(texture, false) : NULL;
    if (t && t->target == GL_TEXTURE_CUBE_MAP) {
        /* the bind-to-edit form takes no cube maps; a layer of one is a face */
        WITH_DRAW_FBO(framebuffer,
                      glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, attachment,
                                             GL_TEXTURE_CUBE_MAP_POSITIVE_X + layer, texture, level));
        return;
    }
    WITH_DRAW_FBO(framebuffer, glFramebufferTextureLayer(GL_DRAW_FRAMEBUFFER, attachment, texture,
                                                         level, layer));
}

void GL4A_APIENTRY glNamedFramebufferDrawBuffer(GLuint framebuffer, GLenum buf)
{
    GET_CTX();
    WITH_DRAW_FBO(framebuffer, glDrawBuffer(buf));
}

void GL4A_APIENTRY glNamedFramebufferDrawBuffers(GLuint framebuffer, GLsizei n, const GLenum *bufs)
{
    GET_CTX();
    WITH_DRAW_FBO(framebuffer, glDrawBuffers(n, bufs));
}

void GL4A_APIENTRY glNamedFramebufferReadBuffer(GLuint framebuffer, GLenum src)
{
    GET_CTX();
    WITH_READ_FBO(framebuffer, glReadBuffer(src));
}

void GL4A_APIENTRY glInvalidateNamedFramebufferData(GLuint framebuffer, GLsizei numAttachments,
                                                    const GLenum *attachments)
{
    GET_CTX();
    WITH_DRAW_FBO(framebuffer, glInvalidateFramebuffer(GL_DRAW_FRAMEBUFFER, numAttachments,
                                                       attachments));
}

void GL4A_APIENTRY glInvalidateNamedFramebufferSubData(GLuint framebuffer, GLsizei numAttachments,
                                                       const GLenum *attachments, GLint x, GLint y,
                                                       GLsizei width, GLsizei height)
{
    GET_CTX();
    WITH_DRAW_FBO(framebuffer, glInvalidateSubFramebuffer(GL_DRAW_FRAMEBUFFER, numAttachments,
                                                          attachments, x, y, width, height));
}

void GL4A_APIENTRY glClearNamedFramebufferiv(GLuint framebuffer, GLenum buffer, GLint drawbuffer,
                                             const GLint *value)
{
    GET_CTX();
    WITH_DRAW_FBO(framebuffer, glClearBufferiv(buffer, drawbuffer, value));
}

void GL4A_APIENTRY glClearNamedFramebufferuiv(GLuint framebuffer, GLenum buffer, GLint drawbuffer,
                                              const GLuint *value)
{
    GET_CTX();
    WITH_DRAW_FBO(framebuffer, glClearBufferuiv(buffer, drawbuffer, value));
}

void GL4A_APIENTRY glClearNamedFramebufferfv(GLuint framebuffer, GLenum buffer, GLint drawbuffer,
                                             const GLfloat *value)
{
    GET_CTX();
    WITH_DRAW_FBO(framebuffer, glClearBufferfv(buffer, drawbuffer, value));
}

void GL4A_APIENTRY glClearNamedFramebufferfi(GLuint framebuffer, GLenum buffer, GLint drawbuffer,
                                             GLfloat depth, GLint stencil)
{
    GET_CTX();
    WITH_DRAW_FBO(framebuffer, glClearBufferfi(buffer, drawbuffer, depth, stencil));
}

void GL4A_APIENTRY glBlitNamedFramebuffer(GLuint readFramebuffer, GLuint drawFramebuffer,
                                          GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1,
                                          GLint dstX0, GLint dstY0, GLint dstX1, GLint dstY1,
                                          GLbitfield mask, GLenum filter)
{
    GET_CTX();
    WITH_READ_FBO(readFramebuffer,
                  WITH_DRAW_FBO(drawFramebuffer,
                                glBlitFramebuffer(srcX0, srcY0, srcX1, srcY1, dstX0, dstY0,
                                                  dstX1, dstY1, mask, filter)));
}

GLenum GL4A_APIENTRY glCheckNamedFramebufferStatus(GLuint framebuffer, GLenum target)
{
    GET_CTX(0);
    GLenum r = 0;
    if (target == GL_READ_FRAMEBUFFER)
        WITH_READ_FBO(framebuffer, r = glCheckFramebufferStatus(GL_READ_FRAMEBUFFER));
    else
        WITH_DRAW_FBO(framebuffer, r = glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER));
    return r;
}

void GL4A_APIENTRY glGetNamedFramebufferParameteriv(GLuint framebuffer, GLenum pname, GLint *param)
{
    GET_CTX();
    WITH_DRAW_FBO(framebuffer, glGetFramebufferParameteriv(GL_DRAW_FRAMEBUFFER, pname, param));
}

void GL4A_APIENTRY glGetNamedFramebufferAttachmentParameteriv(GLuint framebuffer,
                                                              GLenum attachment, GLenum pname,
                                                              GLint *params)
{
    GET_CTX();
    WITH_DRAW_FBO(framebuffer, glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER,
                                                                     attachment, pname, params));
}

/* ------------------------------------------------------------ renderbuffers */

void GL4A_APIENTRY glNamedRenderbufferStorage(GLuint renderbuffer, GLenum internalformat,
                                              GLsizei width, GLsizei height)
{
    GET_CTX();
    WITH_RENDERBUFFER(renderbuffer, glRenderbufferStorage(GL_RENDERBUFFER, internalformat, width,
                                                          height));
}

void GL4A_APIENTRY glNamedRenderbufferStorageMultisample(GLuint renderbuffer, GLsizei samples,
                                                         GLenum internalformat, GLsizei width,
                                                         GLsizei height)
{
    GET_CTX();
    WITH_RENDERBUFFER(renderbuffer, glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples,
                                                                     internalformat, width, height));
}

void GL4A_APIENTRY glGetNamedRenderbufferParameteriv(GLuint renderbuffer, GLenum pname,
                                                     GLint *params)
{
    GET_CTX();
    WITH_RENDERBUFFER(renderbuffer, glGetRenderbufferParameteriv(GL_RENDERBUFFER, pname, params));
}

/* ------------------------------------------------------------ textures */

void GL4A_APIENTRY glTextureBuffer(GLuint texture, GLenum internalformat, GLuint buffer)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glTextureBuffer", glTexBuffer(target, internalformat, buffer));
}

void GL4A_APIENTRY glTextureBufferRange(GLuint texture, GLenum internalformat, GLuint buffer,
                                        GLintptr offset, GLsizeiptr size)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glTextureBufferRange",
                 glTexBufferRange(target, internalformat, buffer, offset, size));
}

void GL4A_APIENTRY glTextureStorage1D(GLuint texture, GLsizei levels, GLenum internalformat,
                                      GLsizei width)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glTextureStorage1D",
                 glTexStorage1D(target, levels, internalformat, width));
}

void GL4A_APIENTRY glTextureStorage2D(GLuint texture, GLsizei levels, GLenum internalformat,
                                      GLsizei width, GLsizei height)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glTextureStorage2D",
                 glTexStorage2D(target, levels, internalformat, width, height));
}

void GL4A_APIENTRY glTextureStorage3D(GLuint texture, GLsizei levels, GLenum internalformat,
                                      GLsizei width, GLsizei height, GLsizei depth)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glTextureStorage3D",
                 glTexStorage3D(target, levels, internalformat, width, height, depth));
}

void GL4A_APIENTRY glTextureStorage2DMultisample(GLuint texture, GLsizei samples,
                                                 GLenum internalformat, GLsizei width,
                                                 GLsizei height, GLboolean fixedsamplelocations)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glTextureStorage2DMultisample",
                 glTexStorage2DMultisample(target, samples, internalformat, width, height,
                                           fixedsamplelocations));
}

void GL4A_APIENTRY glTextureStorage3DMultisample(GLuint texture, GLsizei samples,
                                                 GLenum internalformat, GLsizei width,
                                                 GLsizei height, GLsizei depth,
                                                 GLboolean fixedsamplelocations)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glTextureStorage3DMultisample",
                 glTexStorage3DMultisample(target, samples, internalformat, width, height, depth,
                                           fixedsamplelocations));
}

void GL4A_APIENTRY glTextureSubImage1D(GLuint texture, GLint level, GLint xoffset, GLsizei width,
                                       GLenum format, GLenum type, const void *pixels)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glTextureSubImage1D",
                 glTexSubImage1D(target, level, xoffset, width, format, type, pixels));
}

void GL4A_APIENTRY glTextureSubImage2D(GLuint texture, GLint level, GLint xoffset, GLint yoffset,
                                       GLsizei width, GLsizei height, GLenum format, GLenum type,
                                       const void *pixels)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glTextureSubImage2D",
                 glTexSubImage2D(target, level, xoffset, yoffset, width, height, format, type,
                                 pixels));
}

/* Distance between consecutive images of a 3D upload under the unpack state. */
static size_t unpack_image_stride(struct gl4a_context *ctx, GLenum format, GLenum type,
                                  GLsizei width, GLsizei height)
{
    struct gl4a_pixel_store ps = {
        .row_length = ctx->unpack.row_length, .image_height = ctx->unpack.image_height,
        .alignment = ctx->unpack.alignment };
    size_t row, image, total;
    gl4a_image_layout(&ps, format, type, width, height, 1, &row, &image, &total);
    return (size_t)(ps.image_height > 0 ? ps.image_height : height) * row;
}

void GL4A_APIENTRY glTextureSubImage3D(GLuint texture, GLint level, GLint xoffset, GLint yoffset,
                                       GLint zoffset, GLsizei width, GLsizei height, GLsizei depth,
                                       GLenum format, GLenum type, const void *pixels)
{
    GET_CTX();
    struct gl4a_texture *ct = gl4a_texture_get(texture, false);
    if (ct && ct->target == GL_TEXTURE_CUBE_MAP) {
        /* cube maps are addressed as six layers, one face per image */
        size_t stride = unpack_image_stride(ctx, format, type, width, height);
        WITH_TEXTURE(texture, "glTextureSubImage3D", {
            for (GLsizei i = 0; i < depth; i++)
                glTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + zoffset + i, level, xoffset,
                                yoffset, width, height, format, type,
                                (const uint8_t *)pixels + (ctx->unpack.skip_images + i) * stride);
        });
        return;
    }
    WITH_TEXTURE(texture, "glTextureSubImage3D",
                 glTexSubImage3D(target, level, xoffset, yoffset, zoffset, width, height, depth,
                                 format, type, pixels));
}

void GL4A_APIENTRY glCompressedTextureSubImage1D(GLuint texture, GLint level, GLint xoffset,
                                                 GLsizei width, GLenum format, GLsizei imageSize,
                                                 const void *data)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glCompressedTextureSubImage1D",
                 glCompressedTexSubImage1D(target, level, xoffset, width, format, imageSize, data));
}

void GL4A_APIENTRY glCompressedTextureSubImage2D(GLuint texture, GLint level, GLint xoffset,
                                                 GLint yoffset, GLsizei width, GLsizei height,
                                                 GLenum format, GLsizei imageSize,
                                                 const void *data)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glCompressedTextureSubImage2D",
                 glCompressedTexSubImage2D(target, level, xoffset, yoffset, width, height, format,
                                           imageSize, data));
}

void GL4A_APIENTRY glCompressedTextureSubImage3D(GLuint texture, GLint level, GLint xoffset,
                                                 GLint yoffset, GLint zoffset, GLsizei width,
                                                 GLsizei height, GLsizei depth, GLenum format,
                                                 GLsizei imageSize, const void *data)
{
    GET_CTX();
    struct gl4a_texture *ct = gl4a_texture_get(texture, false);
    if (ct && ct->target == GL_TEXTURE_CUBE_MAP && depth > 0) {
        GLsizei face_size = imageSize / depth;
        WITH_TEXTURE(texture, "glCompressedTextureSubImage3D", {
            for (GLsizei i = 0; i < depth; i++)
                glCompressedTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + zoffset + i, level,
                                          xoffset, yoffset, width, height, format, face_size,
                                          (const uint8_t *)data + (size_t)i * face_size);
        });
        return;
    }
    WITH_TEXTURE(texture, "glCompressedTextureSubImage3D",
                 glCompressedTexSubImage3D(target, level, xoffset, yoffset, zoffset, width, height,
                                           depth, format, imageSize, data));
}

void GL4A_APIENTRY glCopyTextureSubImage1D(GLuint texture, GLint level, GLint xoffset, GLint x,
                                           GLint y, GLsizei width)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glCopyTextureSubImage1D",
                 glCopyTexSubImage1D(target, level, xoffset, x, y, width));
}

void GL4A_APIENTRY glCopyTextureSubImage2D(GLuint texture, GLint level, GLint xoffset,
                                           GLint yoffset, GLint x, GLint y, GLsizei width,
                                           GLsizei height)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glCopyTextureSubImage2D",
                 glCopyTexSubImage2D(target, level, xoffset, yoffset, x, y, width, height));
}

void GL4A_APIENTRY glCopyTextureSubImage3D(GLuint texture, GLint level, GLint xoffset,
                                           GLint yoffset, GLint zoffset, GLint x, GLint y,
                                           GLsizei width, GLsizei height)
{
    GET_CTX();
    struct gl4a_texture *ct = gl4a_texture_get(texture, false);
    if (ct && ct->target == GL_TEXTURE_CUBE_MAP) {
        WITH_TEXTURE(texture, "glCopyTextureSubImage3D",
                     glCopyTexSubImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + zoffset, level, xoffset,
                                         yoffset, x, y, width, height));
        return;
    }
    WITH_TEXTURE(texture, "glCopyTextureSubImage3D",
                 glCopyTexSubImage3D(target, level, xoffset, yoffset, zoffset, x, y, width, height));
}

#define TEXTURE_PARAM(fn, T, call)                                                         \
    void GL4A_APIENTRY fn(GLuint texture, GLenum pname, T param)                           \
    {                                                                                      \
        GET_CTX();                                                                         \
        WITH_TEXTURE(texture, #fn, call(target, pname, param));                            \
    }
TEXTURE_PARAM(glTextureParameterf, GLfloat, glTexParameterf)
TEXTURE_PARAM(glTextureParameterfv, const GLfloat *, glTexParameterfv)
TEXTURE_PARAM(glTextureParameteri, GLint, glTexParameteri)
TEXTURE_PARAM(glTextureParameteriv, const GLint *, glTexParameteriv)
TEXTURE_PARAM(glTextureParameterIiv, const GLint *, glTexParameterIiv)
TEXTURE_PARAM(glTextureParameterIuiv, const GLuint *, glTexParameterIuiv)
TEXTURE_PARAM(glGetTextureParameterfv, GLfloat *, glGetTexParameterfv)
TEXTURE_PARAM(glGetTextureParameteriv, GLint *, glGetTexParameteriv)
TEXTURE_PARAM(glGetTextureParameterIiv, GLint *, glGetTexParameterIiv)
TEXTURE_PARAM(glGetTextureParameterIuiv, GLuint *, glGetTexParameterIuiv)

void GL4A_APIENTRY glGenerateTextureMipmap(GLuint texture)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glGenerateTextureMipmap", glGenerateMipmap(target));
}

void GL4A_APIENTRY glBindTextureUnit(GLuint unit, GLuint texture)
{
    GET_CTX();
    glBindTextures(unit, 1, &texture);
}

void GL4A_APIENTRY glGetTextureLevelParameteriv(GLuint texture, GLint level, GLenum pname,
                                                GLint *params)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glGetTextureLevelParameteriv",
                 glGetTexLevelParameteriv(target == GL_TEXTURE_CUBE_MAP
                                              ? GL_TEXTURE_CUBE_MAP_POSITIVE_X : target,
                                          level, pname, params));
}

void GL4A_APIENTRY glGetTextureLevelParameterfv(GLuint texture, GLint level, GLenum pname,
                                                GLfloat *params)
{
    GET_CTX();
    WITH_TEXTURE(texture, "glGetTextureLevelParameterfv",
                 glGetTexLevelParameterfv(target == GL_TEXTURE_CUBE_MAP
                                              ? GL_TEXTURE_CUBE_MAP_POSITIVE_X : target,
                                          level, pname, params));
}

void GL4A_APIENTRY glGetTextureImage(GLuint texture, GLint level, GLenum format, GLenum type,
                                     GLsizei bufSize, void *pixels)
{
    GET_CTX();
    gl4a_get_texture_sub_image(ctx, texture, level, 0, 0, 0, -1, -1, -1, format, type, bufSize,
                               pixels);
}

void GL4A_APIENTRY glGetTextureSubImage(GLuint texture, GLint level, GLint xoffset,
                                        GLint yoffset, GLint zoffset, GLsizei width,
                                        GLsizei height, GLsizei depth, GLenum format, GLenum type,
                                        GLsizei bufSize, void *pixels)
{
    GET_CTX();
    gl4a_get_texture_sub_image(ctx, texture, level, xoffset, yoffset, zoffset, width, height,
                               depth, format, type, bufSize, pixels);
}

void GL4A_APIENTRY glGetCompressedTextureImage(GLuint texture, GLint level, GLsizei bufSize,
                                               void *pixels)
{
    GET_CTX();
    (void)bufSize;
    WITH_TEXTURE(texture, "glGetCompressedTextureImage",
                 glGetCompressedTexImage(target, level, pixels));
}

void GL4A_APIENTRY glGetCompressedTextureSubImage(GLuint texture, GLint level, GLint xoffset,
                                                  GLint yoffset, GLint zoffset, GLsizei width,
                                                  GLsizei height, GLsizei depth, GLsizei bufSize,
                                                  void *pixels)
{
    GET_CTX();
    GL4A_WARN_ONCE("glGetCompressedTextureSubImage is not supported on OpenGL ES");
    gl4a_set_error(ctx, GL_INVALID_OPERATION, "glGetCompressedTextureSubImage unsupported");
}

void GL4A_APIENTRY glGetnCompressedTexImage(GLenum target, GLint lod, GLsizei bufSize,
                                            void *pixels)
{
    (void)bufSize;
    glGetCompressedTexImage(target, lod, pixels);
}

/* ------------------------------------------------------------ vertex arrays */

void GL4A_APIENTRY glDisableVertexArrayAttrib(GLuint vaobj, GLuint index)
{
    GET_CTX();
    WITH_VAO(vaobj, glDisableVertexAttribArray(index));
}

void GL4A_APIENTRY glEnableVertexArrayAttrib(GLuint vaobj, GLuint index)
{
    GET_CTX();
    WITH_VAO(vaobj, glEnableVertexAttribArray(index));
}

void GL4A_APIENTRY glVertexArrayElementBuffer(GLuint vaobj, GLuint buffer)
{
    GET_CTX();
    WITH_VAO(vaobj, glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buffer));
}

void GL4A_APIENTRY glVertexArrayVertexBuffer(GLuint vaobj, GLuint bindingindex, GLuint buffer,
                                             GLintptr offset, GLsizei stride)
{
    GET_CTX();
    WITH_VAO(vaobj, glBindVertexBuffer(bindingindex, buffer, offset, stride));
}

void GL4A_APIENTRY glVertexArrayVertexBuffers(GLuint vaobj, GLuint first, GLsizei count,
                                              const GLuint *buffers, const GLintptr *offsets,
                                              const GLsizei *strides)
{
    GET_CTX();
    WITH_VAO(vaobj, glBindVertexBuffers(first, count, buffers, offsets, strides));
}

void GL4A_APIENTRY glVertexArrayAttribBinding(GLuint vaobj, GLuint attribindex,
                                              GLuint bindingindex)
{
    GET_CTX();
    WITH_VAO(vaobj, glVertexAttribBinding(attribindex, bindingindex));
}

void GL4A_APIENTRY glVertexArrayAttribFormat(GLuint vaobj, GLuint attribindex, GLint size,
                                             GLenum type, GLboolean normalized,
                                             GLuint relativeoffset)
{
    GET_CTX();
    WITH_VAO(vaobj, glVertexAttribFormat(attribindex, size, type, normalized, relativeoffset));
}

void GL4A_APIENTRY glVertexArrayAttribIFormat(GLuint vaobj, GLuint attribindex, GLint size,
                                              GLenum type, GLuint relativeoffset)
{
    GET_CTX();
    WITH_VAO(vaobj, glVertexAttribIFormat(attribindex, size, type, relativeoffset));
}

void GL4A_APIENTRY glVertexArrayAttribLFormat(GLuint vaobj, GLuint attribindex, GLint size,
                                              GLenum type, GLuint relativeoffset)
{
    GET_CTX();
    WITH_VAO(vaobj, glVertexAttribLFormat(attribindex, size, type, relativeoffset));
}

void GL4A_APIENTRY glVertexArrayBindingDivisor(GLuint vaobj, GLuint bindingindex, GLuint divisor)
{
    GET_CTX();
    WITH_VAO(vaobj, glVertexBindingDivisor(bindingindex, divisor));
}

void GL4A_APIENTRY glGetVertexArrayiv(GLuint vaobj, GLenum pname, GLint *param)
{
    GET_CTX();
    if (pname != GL_ELEMENT_ARRAY_BUFFER_BINDING) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetVertexArrayiv(%s)", gl4a_enum_str(pname));
        return;
    }
    WITH_VAO(vaobj, glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, param));
}

void GL4A_APIENTRY glGetVertexArrayIndexediv(GLuint vaobj, GLuint index, GLenum pname,
                                             GLint *param)
{
    GET_CTX();
    if (pname == GL_VERTEX_BINDING_OFFSET) {
        GLint64 v = 0;
        WITH_VAO(vaobj, glGetInteger64i_v(pname, index, &v));
        *param = (GLint)v;
        return;
    }
    if (pname == GL_VERTEX_BINDING_STRIDE || pname == GL_VERTEX_BINDING_DIVISOR ||
        pname == GL_VERTEX_BINDING_BUFFER) {
        WITH_VAO(vaobj, glGetIntegeri_v(pname, index, param));
        return;
    }
    WITH_VAO(vaobj, glGetVertexAttribiv(index, pname, param));
}

void GL4A_APIENTRY glGetVertexArrayIndexed64iv(GLuint vaobj, GLuint index, GLenum pname,
                                               GLint64 *param)
{
    GET_CTX();
    WITH_VAO(vaobj, glGetInteger64i_v(pname, index, param));
}

/* ------------------------------------------------------------ transform feedback */

void GL4A_APIENTRY glTransformFeedbackBufferBase(GLuint xfb, GLuint index, GLuint buffer)
{
    GET_CTX();
    /* the named form leaves the generic GL_TRANSFORM_FEEDBACK_BUFFER binding alone */
    GLuint generic = ctx->transform_feedback_buffer;
    WITH_XFB(xfb, glBindBufferBase(GL_TRANSFORM_FEEDBACK_BUFFER, index, buffer));
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, generic);
}

void GL4A_APIENTRY glTransformFeedbackBufferRange(GLuint xfb, GLuint index, GLuint buffer,
                                                  GLintptr offset, GLsizeiptr size)
{
    GET_CTX();
    GLuint generic = ctx->transform_feedback_buffer;
    WITH_XFB(xfb, glBindBufferRange(GL_TRANSFORM_FEEDBACK_BUFFER, index, buffer, offset, size));
    glBindBuffer(GL_TRANSFORM_FEEDBACK_BUFFER, generic);
}

void GL4A_APIENTRY glGetTransformFeedbackiv(GLuint xfb, GLenum pname, GLint *param)
{
    GET_CTX();
    GLenum q = pname == GL_TRANSFORM_FEEDBACK_PAUSED ? GL_TRANSFORM_FEEDBACK_PAUSED
               : pname == GL_TRANSFORM_FEEDBACK_ACTIVE ? GL_TRANSFORM_FEEDBACK_ACTIVE : 0;
    if (!q) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetTransformFeedbackiv(%s)", gl4a_enum_str(pname));
        return;
    }
    WITH_XFB(xfb, glGetIntegerv(q, param));
}

void GL4A_APIENTRY glGetTransformFeedbacki_v(GLuint xfb, GLenum pname, GLuint index, GLint *param)
{
    GET_CTX();
    WITH_XFB(xfb, glGetIntegeri_v(pname, index, param));
}

void GL4A_APIENTRY glGetTransformFeedbacki64_v(GLuint xfb, GLenum pname, GLuint index,
                                               GLint64 *param)
{
    GET_CTX();
    WITH_XFB(xfb, glGetInteger64i_v(pname, index, param));
}
