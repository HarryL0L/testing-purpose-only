/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Internal rendering helpers: state save/restore around GL4ALL's own draws, and
 * depth/stencil readback (ES cannot glReadPixels depth or stencil). */
#include "gl4a_internal.h"
#include "helpers.h"
#include "shader/translate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ state guard */

static const GLenum guarded_caps[] = { GL_BLEND, GL_CULL_FACE, GL_DEPTH_TEST, GL_STENCIL_TEST,
                                       GL_SCISSOR_TEST, GL_RASTERIZER_DISCARD, GL_DITHER,
                                       GL_POLYGON_OFFSET_FILL, GL_SAMPLE_ALPHA_TO_COVERAGE,
                                       GL_SAMPLE_COVERAGE };

void gl4a_state_save(struct gl4a_context *ctx, struct gl4a_saved_state *s)
{
    gl4a_es.glGetIntegerv(GL_CURRENT_PROGRAM, &s->program);
    gl4a_es.glGetIntegerv(GL_PROGRAM_PIPELINE_BINDING, &s->pipeline);
    gl4a_es.glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &s->vao);
    gl4a_es.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &s->draw_fbo);
    gl4a_es.glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &s->read_fbo);
    gl4a_es.glGetIntegerv(GL_VIEWPORT, s->viewport);
    gl4a_es.glGetIntegerv(GL_ACTIVE_TEXTURE, &s->active_texture);
    gl4a_es.glActiveTexture(GL_TEXTURE0);
    gl4a_es.glGetIntegerv(GL_TEXTURE_BINDING_2D, &s->tex2d);
    gl4a_es.glGetIntegerv(GL_SAMPLER_BINDING, &s->sampler);
    gl4a_es.glGetBooleanv(GL_COLOR_WRITEMASK, s->color_mask);
    gl4a_es.glGetBooleanv(GL_DEPTH_WRITEMASK, &s->depth_mask);
    gl4a_es.glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &s->pack_buffer);
    gl4a_es.glGetIntegerv(GL_PACK_ALIGNMENT, &s->pack_alignment);
    gl4a_es.glGetIntegerv(GL_PACK_ROW_LENGTH, &s->pack_row_length);
    gl4a_es.glGetIntegerv(GL_PACK_SKIP_ROWS, &s->pack_skip_rows);
    gl4a_es.glGetIntegerv(GL_PACK_SKIP_PIXELS, &s->pack_skip_pixels);
    for (unsigned i = 0; i < GL4A_ARRAY_SIZE(guarded_caps); i++)
        s->caps[i] = gl4a_es.glIsEnabled(guarded_caps[i]);

    /* neutral state for helper draws */
    if (s->pipeline)
        gl4a_es.glBindProgramPipeline(0);
    for (unsigned i = 0; i < GL4A_ARRAY_SIZE(guarded_caps); i++)
        if (s->caps[i])
            gl4a_es.glDisable(guarded_caps[i]);
    gl4a_es.glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    gl4a_es.glDepthMask(GL_FALSE);
    gl4a_es.glBindSampler(0, 0);
    if (s->pack_buffer)
        gl4a_es.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    gl4a_es.glPixelStorei(GL_PACK_ALIGNMENT, 4);
    gl4a_es.glPixelStorei(GL_PACK_ROW_LENGTH, 0);
    gl4a_es.glPixelStorei(GL_PACK_SKIP_ROWS, 0);
    gl4a_es.glPixelStorei(GL_PACK_SKIP_PIXELS, 0);
    if (!ctx->helper_vao)
        gl4a_es.glGenVertexArrays(1, &ctx->helper_vao);
    gl4a_es.glBindVertexArray(ctx->helper_vao);
}

void gl4a_state_restore(struct gl4a_context *ctx, const struct gl4a_saved_state *s)
{
    for (unsigned i = 0; i < GL4A_ARRAY_SIZE(guarded_caps); i++)
        if (s->caps[i])
            gl4a_es.glEnable(guarded_caps[i]);
    gl4a_es.glColorMask(s->color_mask[0], s->color_mask[1], s->color_mask[2], s->color_mask[3]);
    gl4a_es.glDepthMask(s->depth_mask);
    gl4a_es.glBindSampler(0, s->sampler);
    gl4a_es.glBindTexture(GL_TEXTURE_2D, s->tex2d);
    gl4a_es.glActiveTexture(s->active_texture);
    gl4a_es.glViewport(s->viewport[0], s->viewport[1], s->viewport[2], s->viewport[3]);
    gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s->draw_fbo);
    gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, s->read_fbo);
    gl4a_es.glBindVertexArray(s->vao);
    gl4a_es.glUseProgram(s->program);
    if (s->pipeline)
        gl4a_es.glBindProgramPipeline(s->pipeline);
    gl4a_es.glBindBuffer(GL_PIXEL_PACK_BUFFER, s->pack_buffer);
    gl4a_es.glPixelStorei(GL_PACK_ALIGNMENT, s->pack_alignment);
    gl4a_es.glPixelStorei(GL_PACK_ROW_LENGTH, s->pack_row_length);
    gl4a_es.glPixelStorei(GL_PACK_SKIP_ROWS, s->pack_skip_rows);
    gl4a_es.glPixelStorei(GL_PACK_SKIP_PIXELS, s->pack_skip_pixels);
}

/* ------------------------------------------------------------ helper programs */

static GLuint compile_es_program(const char *vs_src, const char *fs_src)
{
    char vs_buf[1024], fs_buf[2048];
    snprintf(vs_buf, sizeof(vs_buf), "#version %d es\n%s", gl4a_caps.essl_version, vs_src);
    snprintf(fs_buf, sizeof(fs_buf), "#version %d es\n%s", gl4a_caps.essl_version, fs_src);
    const char *srcs[2] = { vs_buf, fs_buf };
    GLenum types[2] = { GL_VERTEX_SHADER, GL_FRAGMENT_SHADER };
    GLuint p = gl4a_es.glCreateProgram();
    for (int i = 0; i < 2; i++) {
        if (!gl4a_validate_essl(types[i], srcs[i]))
            GL4A_ERROR("internal helper shader is not valid GLSL ES");
        GLuint s = gl4a_es.glCreateShader(types[i]);
        gl4a_es.glShaderSource(s, 1, &srcs[i], NULL);
        gl4a_es.glCompileShader(s);
        GLint ok = 0;
        gl4a_es.glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[1024];
            gl4a_es.glGetShaderInfoLog(s, sizeof(log), NULL, log);
            GL4A_ERROR("internal helper shader failed: %s", log);
        }
        gl4a_es.glAttachShader(p, s);
        gl4a_es.glDeleteShader(s);
    }
    gl4a_es.glLinkProgram(p);
    GLint ok = 0;
    gl4a_es.glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        GL4A_ERROR("internal helper program failed to link");
        gl4a_es.glDeleteProgram(p);
        return 0;
    }
    return p;
}

static const char *fullscreen_vs =
    "void main() {\n"
    "  vec2 p = vec2(float((gl_VertexID & 1) * 4 - 1), float((gl_VertexID & 2) * 2 - 1));\n"
    "  gl_Position = vec4(p, 0.0, 1.0);\n"
    "}\n";

/* Writes the bits of the depth value (or the stencil value) into RGBA8. */
static const char *depth_fs =
    "precision highp float; precision highp int;\n"
    "uniform highp sampler2D src;\n"
    "uniform ivec2 origin;\n"
    "out vec4 o;\n"
    "void main() {\n"
    "  float d = texelFetch(src, ivec2(gl_FragCoord.xy) + origin, 0).r;\n"
    "  uvec4 b = (uvec4(floatBitsToUint(d)) >> uvec4(0u, 8u, 16u, 24u)) & 0xffu;\n"
    "  o = vec4(b) / 255.0;\n"
    "}\n";
static const char *stencil_fs =
    "precision highp float; precision highp int;\n"
    "uniform highp usampler2D src;\n"
    "uniform ivec2 origin;\n"
    "out vec4 o;\n"
    "void main() {\n"
    "  uint s = texelFetch(src, ivec2(gl_FragCoord.xy) + origin, 0).r;\n"
    "  o = vec4(float(s & 0xffu) / 255.0, 0.0, 0.0, 1.0);\n"
    "}\n";

static pthread_mutex_t prog_lock = PTHREAD_MUTEX_INITIALIZER;
static GLuint programs[GL4A_HELPER_COUNT];

GLuint gl4a_helper_program(enum gl4a_helper_prog which)
{
    pthread_mutex_lock(&prog_lock);
    if (!programs[which]) {
        const char *fs = which == GL4A_HELPER_DEPTH_TO_RGBA ? depth_fs : stencil_fs;
        programs[which] = compile_es_program(fullscreen_vs, fs);
    }
    GLuint p = programs[which];
    pthread_mutex_unlock(&prog_lock);
    return p;
}

/* ------------------------------------------------------------ depth / stencil readback */

static GLint attachment_param(GLenum att, GLenum pname)
{
    GLint v = 0;
    gl4a_es.glGetFramebufferAttachmentParameteriv(GL_READ_FRAMEBUFFER, att, pname, &v);
    return v;
}

static GLenum depth_format_of_read_fb(bool *has_stencil, bool *found)
{
    /* Attachment parameters other than OBJECT_TYPE are errors on empty attachments. */
    bool has_depth = attachment_param(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE) != GL_NONE;
    *has_stencil = attachment_param(GL_STENCIL_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE) != GL_NONE;
    *found = has_depth || *has_stencil;
    if (!*found)
        return GL_NONE;
    if (!has_depth)
        return GL_STENCIL_INDEX8;
    GLint dbits = attachment_param(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE);
    GLint ctype = attachment_param(GL_DEPTH_ATTACHMENT, GL_FRAMEBUFFER_ATTACHMENT_COMPONENT_TYPE);
    if (ctype == GL_FLOAT)
        return *has_stencil ? GL_DEPTH32F_STENCIL8 : GL_DEPTH_COMPONENT32F;
    if (dbits <= 16 && !*has_stencil)
        return GL_DEPTH_COMPONENT16;
    return *has_stencil ? GL_DEPTH24_STENCIL8 : GL_DEPTH_COMPONENT24;
}

bool gl4a_read_depth_stencil(struct gl4a_context *ctx, GLint x, GLint y, GLsizei w, GLsizei h,
                             float *depth, uint8_t *stencil)
{
    bool has_stencil = false, found = false;
    GLint read_fbo = 0;
    gl4a_es.glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fbo);
    GLenum fmt = depth_format_of_read_fb(&has_stencil, &found);
    if (!found) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "no depth/stencil buffer to read");
        return false;
    }
    if (stencil && !has_stencil) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "no stencil buffer to read");
        return false;
    }
    if (depth && fmt == GL_STENCIL_INDEX8) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "no depth buffer to read");
        return false;
    }
    /* Size of the read framebuffer (blits of multisampled data need equal rects). */
    GLint fw = x + w, fh = y + h;
    struct gl4a_saved_state st;
    gl4a_state_save(ctx, &st);

    /* A private FBO: the source may itself be one of the context's helper FBOs. */
    GLuint fbo;
    gl4a_es.glGenFramebuffers(1, &fbo);
    GLuint tex[2];
    gl4a_es.glGenTextures(2, tex);
    /* tex[0]: depth/stencil copy, tex[1]: RGBA8 output */
    gl4a_es.glBindTexture(GL_TEXTURE_2D, tex[0]);
    gl4a_es.glTexStorage2D(GL_TEXTURE_2D, 1, fmt, fw, fh);
    gl4a_es.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    gl4a_es.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    gl4a_es.glBindTexture(GL_TEXTURE_2D, tex[1]);
    gl4a_es.glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, w, h);

    GLenum ds_att = fmt == GL_STENCIL_INDEX8 ? GL_STENCIL_ATTACHMENT
                    : has_stencil            ? GL_DEPTH_STENCIL_ATTACHMENT
                                             : GL_DEPTH_ATTACHMENT;
    gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    gl4a_es.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, ds_att, GL_TEXTURE_2D, tex[0], 0);
    GLenum none = GL_NONE;
    gl4a_es.glDrawBuffers(1, &none);
    gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, read_fbo);
    GLbitfield mask = (fmt != GL_STENCIL_INDEX8 ? GL_DEPTH_BUFFER_BIT : 0) |
                      (has_stencil ? GL_STENCIL_BUFFER_BIT : 0);
    gl4a_es.glBlitFramebuffer(x, y, x + w, y + h, x, y, x + w, y + h, mask, GL_NEAREST);
    gl4a_es.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, ds_att, GL_TEXTURE_2D, 0, 0);

    gl4a_es.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                   tex[1], 0);
    GLenum att0 = GL_COLOR_ATTACHMENT0;
    gl4a_es.glDrawBuffers(1, &att0);
    gl4a_es.glViewport(0, 0, w, h);
    gl4a_es.glActiveTexture(GL_TEXTURE0);
    gl4a_es.glBindTexture(GL_TEXTURE_2D, tex[0]);
    bool ok = true;
    uint8_t *rgba = malloc((size_t)w * h * 4);
    for (int pass = 0; pass < 2 && ok; pass++) {
        if ((pass == 0 && !depth) || (pass == 1 && !stencil))
            continue;
        GLuint prog = gl4a_helper_program(pass == 0 ? GL4A_HELPER_DEPTH_TO_RGBA
                                                    : GL4A_HELPER_STENCIL_TO_RGBA);
        if (!prog) {
            ok = false;
            break;
        }
        if (has_stencil && fmt != GL_STENCIL_INDEX8)
            gl4a_es.glTexParameteri(GL_TEXTURE_2D, GL_DEPTH_STENCIL_TEXTURE_MODE,
                                    pass == 0 ? GL_DEPTH_COMPONENT : GL_STENCIL_INDEX);
        gl4a_es.glUseProgram(prog);
        gl4a_es.glUniform1i(gl4a_es.glGetUniformLocation(prog, "src"), 0);
        gl4a_es.glUniform2i(gl4a_es.glGetUniformLocation(prog, "origin"), x, y);
        gl4a_es.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        gl4a_es.glReadBuffer(GL_COLOR_ATTACHMENT0);
        gl4a_es.glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        for (size_t i = 0; i < (size_t)w * h; i++) {
            if (pass == 0) {
                uint32_t bits = rgba[i * 4] | rgba[i * 4 + 1] << 8 | rgba[i * 4 + 2] << 16 |
                                (uint32_t)rgba[i * 4 + 3] << 24;
                memcpy(&depth[i], &bits, 4);
            } else {
                stencil[i] = rgba[i * 4];
            }
        }
    }
    free(rgba);
    gl4a_es.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, 0, 0);
    gl4a_es.glDeleteTextures(2, tex);
    gl4a_state_restore(ctx, &st);
    gl4a_es.glDeleteFramebuffers(1, &fbo);
    return ok;
}

/* ------------------------------------------------------------ texture fetch readback */

static GLuint fetch_programs[3][4]; /* kind x {2D, 2D array, 3D, cube} */

static GLuint fetch_program(enum gl4a_fetch_kind kind, int tgt)
{
    pthread_mutex_lock(&prog_lock);
    GLuint p = fetch_programs[kind][tgt];
    if (!p) {
        static const char *prefix[3] = { "", "i", "u" };
        static const char *samplers[4] = { "sampler2D", "sampler2DArray", "sampler3D", "samplerCube" };
        static const char *fetch[4] = {
            "texelFetch(src, px, level)",
            "texelFetch(src, ivec3(px, layer), level)",
            "texelFetch(src, ivec3(px, layer), level)",
            "textureLod(src, cube_dir(px), float(level))",
        };
        char fs[2048];
        snprintf(fs, sizeof(fs),
                 "precision highp float; precision highp int;\n"
                 "uniform highp %s%s src;\n"
                 "uniform int level, layer, face;\n"
                 "out highp %svec4 o;\n"
                 "vec3 cube_dir(ivec2 p) {\n"
                 "  vec2 uv = (vec2(p) + 0.5) / vec2(textureSize(src, level)) * 2.0 - 1.0;\n"
                 "  if (face == 0) return vec3(1.0, -uv.y, -uv.x);\n"
                 "  if (face == 1) return vec3(-1.0, -uv.y, uv.x);\n"
                 "  if (face == 2) return vec3(uv.x, 1.0, uv.y);\n"
                 "  if (face == 3) return vec3(uv.x, -1.0, -uv.y);\n"
                 "  if (face == 4) return vec3(uv.x, -uv.y, 1.0);\n"
                 "  return vec3(-uv.x, -uv.y, -1.0);\n"
                 "}\n"
                 "void main() { ivec2 px = ivec2(gl_FragCoord.xy); o = %s; }\n",
                 prefix[kind], samplers[tgt], prefix[kind], fetch[tgt]);
        if (tgt != 3) {
            /* cube_dir() uses textureSize of a cube sampler; drop it elsewhere */
            char *c = strstr(fs, "vec3 cube_dir");
            char *e = c ? strstr(c, "}\n") : NULL;
            if (c && e)
                memmove(c, e + 2, strlen(e + 2) + 1);
        }
        p = compile_es_program(fullscreen_vs, fs);
        fetch_programs[kind][tgt] = p;
    }
    pthread_mutex_unlock(&prog_lock);
    return p;
}

bool gl4a_fetch_texture(struct gl4a_context *ctx, GLuint tex, GLenum es_target, GLenum face,
                        GLint level, GLint layer, GLsizei w, GLsizei h,
                        enum gl4a_fetch_kind kind, void *out)
{
    int tgt = es_target == GL_TEXTURE_2D_ARRAY || es_target == GL_TEXTURE_CUBE_MAP_ARRAY ? 1
              : es_target == GL_TEXTURE_3D                                              ? 2
              : es_target == GL_TEXTURE_CUBE_MAP                                        ? 3
                                                                                        : 0;
    if (es_target == GL_TEXTURE_CUBE_MAP_ARRAY)
        return false;
    GLuint prog = fetch_program(kind, tgt);
    if (!prog)
        return false;
    GLenum ifmt = kind == GL4A_FETCH_FLOAT ? (gl4a_caps.color_buffer_float ? GL_RGBA32F : GL_RGBA16F)
                  : kind == GL4A_FETCH_INT ? GL_RGBA32I : GL_RGBA32UI;
    struct gl4a_saved_state st;
    gl4a_state_save(ctx, &st);
    GLint prev_bind = 0;
    GLenum bind_query = tgt == 1 ? GL_TEXTURE_BINDING_2D_ARRAY : tgt == 2 ? GL_TEXTURE_BINDING_3D
                        : tgt == 3 ? GL_TEXTURE_BINDING_CUBE_MAP : GL_TEXTURE_BINDING_2D;
    gl4a_es.glGetIntegerv(bind_query, &prev_bind);

    GLuint fbo, rt, sampler;
    GLint base_level = 0, max_level = 1000;
    gl4a_stash_es_error(ctx);
    gl4a_es.glGenFramebuffers(1, &fbo);
    gl4a_es.glGenTextures(1, &rt);
    gl4a_es.glGenSamplers(1, &sampler);
    gl4a_es.glBindTexture(GL_TEXTURE_2D, rt);
    gl4a_es.glTexStorage2D(GL_TEXTURE_2D, 1, ifmt, w, h);
    gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fbo);
    gl4a_es.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, rt, 0);
    GLenum att = GL_COLOR_ATTACHMENT0;
    gl4a_es.glDrawBuffers(1, &att);
    bool ok = gl4a_es.glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (ok) {
        /* Non-mipmapped filtering keeps the texture complete with just the level
         * being read, which becomes the base level for the duration of the fetch. */
        gl4a_es.glSamplerParameteri(sampler, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl4a_es.glSamplerParameteri(sampler, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl4a_es.glBindSampler(0, sampler);
        gl4a_es.glActiveTexture(GL_TEXTURE0);
        gl4a_es.glBindTexture(es_target, tex);
        gl4a_es.glGetTexParameteriv(es_target, GL_TEXTURE_BASE_LEVEL, &base_level);
        gl4a_es.glGetTexParameteriv(es_target, GL_TEXTURE_MAX_LEVEL, &max_level);
        gl4a_es.glTexParameteri(es_target, GL_TEXTURE_BASE_LEVEL, level);
        gl4a_es.glTexParameteri(es_target, GL_TEXTURE_MAX_LEVEL, level);
        gl4a_es.glUseProgram(prog);
        gl4a_es.glUniform1i(gl4a_es.glGetUniformLocation(prog, "src"), 0);
        gl4a_es.glUniform1i(gl4a_es.glGetUniformLocation(prog, "level"), 0);
        gl4a_es.glUniform1i(gl4a_es.glGetUniformLocation(prog, "layer"), layer);
        gl4a_es.glUniform1i(gl4a_es.glGetUniformLocation(prog, "face"),
                            face ? (GLint)(face - GL_TEXTURE_CUBE_MAP_POSITIVE_X) : 0);
        gl4a_es.glViewport(0, 0, w, h);
        gl4a_es.glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, fbo);
        gl4a_es.glReadBuffer(GL_COLOR_ATTACHMENT0);
        GLenum rf = kind == GL4A_FETCH_FLOAT ? GL_RGBA : GL_RGBA_INTEGER;
        GLenum rt_type = kind == GL4A_FETCH_FLOAT ? GL_FLOAT : kind == GL4A_FETCH_INT ? GL_INT
                                                                                    : GL_UNSIGNED_INT;
        gl4a_es.glReadPixels(0, 0, w, h, rf, rt_type, out);
        ok = gl4a_es.glGetError() == GL_NO_ERROR;
        gl4a_es.glTexParameteri(es_target, GL_TEXTURE_BASE_LEVEL, base_level);
        gl4a_es.glTexParameteri(es_target, GL_TEXTURE_MAX_LEVEL, max_level);
    }
    gl4a_es.glBindTexture(es_target, prev_bind);
    gl4a_es.glDeleteSamplers(1, &sampler);
    gl4a_es.glDeleteTextures(1, &rt);
    gl4a_state_restore(ctx, &st);
    gl4a_es.glDeleteFramebuffers(1, &fbo);
    return ok;
}

/* ------------------------------------------------------------ driver probes */

/* ES requires the baseInstance field of indirect draw commands to be zero; many
 * drivers honour it anyway. Renders one pixel with baseInstance = 1 and an
 * instanced color to find out. */
bool gl4a_probe_indirect_base_instance(struct gl4a_context *ctx)
{
    static const char *vs =
        "layout(location = 0) in vec4 col;\n"
        "out vec4 c;\n"
        "void main() {\n"
        "  c = col;\n"
        "  if (gl_InstanceID != 0) c.b = 1.0;\n" /* GL: instance ids start at 0 */
        "  vec2 p = vec2(float((gl_VertexID & 1) * 4 - 1), float((gl_VertexID & 2) * 2 - 1));\n"
        "  gl_Position = vec4(p, 0.0, 1.0);\n"
        "}\n";
    static const char *fs = "precision mediump float; in vec4 c; out vec4 o; void main() { o = c; }\n";
    GLuint prog = compile_es_program(vs, fs);
    if (!prog)
        return false;
    struct gl4a_saved_state st;
    gl4a_state_save(ctx, &st);
    GLuint vao, bufs[2], tex, fbo;
    gl4a_es.glGenVertexArrays(1, &vao);
    gl4a_es.glBindVertexArray(vao);
    gl4a_es.glGenBuffers(2, bufs);
    static const GLubyte colors[] = { 255, 0, 0, 255, 0, 255, 0, 255 };
    gl4a_es.glBindBuffer(GL_ARRAY_BUFFER, bufs[0]);
    gl4a_es.glBufferData(GL_ARRAY_BUFFER, sizeof(colors), colors, GL_STATIC_DRAW);
    gl4a_es.glVertexAttribPointer(0, 4, GL_UNSIGNED_BYTE, GL_TRUE, 0, NULL);
    gl4a_es.glVertexAttribDivisor(0, 1);
    gl4a_es.glEnableVertexAttribArray(0);
    static const GLuint cmd[4] = { 3, 1, 0, 1 }; /* count, instances, first, baseInstance */
    gl4a_es.glBindBuffer(GL_DRAW_INDIRECT_BUFFER, bufs[1]);
    gl4a_es.glBufferData(GL_DRAW_INDIRECT_BUFFER, sizeof(cmd), cmd, GL_STATIC_DRAW);
    gl4a_es.glGenTextures(1, &tex);
    gl4a_es.glBindTexture(GL_TEXTURE_2D, tex);
    gl4a_es.glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, 1, 1);
    gl4a_es.glGenFramebuffers(1, &fbo);
    gl4a_es.glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    gl4a_es.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
    gl4a_es.glViewport(0, 0, 1, 1);
    gl4a_es.glUseProgram(prog);
    gl4a_es.glDrawArraysIndirect(GL_TRIANGLES, NULL);
    GLubyte px[4] = { 0 };
    gl4a_es.glReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    while (gl4a_es.glGetError() != GL_NO_ERROR)
        ;
    gl4a_es.glDeleteFramebuffers(1, &fbo);
    gl4a_es.glDeleteTextures(1, &tex);
    gl4a_es.glDeleteBuffers(2, bufs);
    gl4a_es.glDeleteVertexArrays(1, &vao);
    gl4a_es.glDeleteProgram(prog);
    gl4a_state_restore(ctx, &st);
    gl4a_es.glBindBuffer(GL_ARRAY_BUFFER, ctx->array_buffer);
    gl4a_es.glBindBuffer(GL_DRAW_INDIRECT_BUFFER, ctx->draw_indirect_buffer);
    bool ok = px[1] > 128 && px[0] < 128;
    gl4a_caps.indirect_instance_bias = ok && px[2] > 128;
    GL4A_DEBUG("driver %s baseInstance in indirect draws%s", ok ? "honours" : "ignores",
               gl4a_caps.indirect_instance_bias ? " and adds it to gl_InstanceID" : "");
    return ok;
}
