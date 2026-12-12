/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Compute-shader versions of emulations that would otherwise read buffers back
 * on the CPU (and stall on the GPU): index rewriting for primitive restart with
 * an arbitrary index, wireframe/point index generation for polygon modes, and
 * buffer clears. Requires ES 3.1 compute shaders. */
#include "gl4a_internal.h"
#include "shader/translate.h"

#include <string.h>

/* One program, two kernels selected by u_kernel:
 *  0: copy indices, replacing u_restart by the type's maximum (one output word
 *     per invocation, packed like the input);
 *  1: emit 6 line indices (or 3 point indices) per triangle of a list, strip or
 *     fan, reading indices of any type (u_size 0: generated from u_first);
 *  2: fill words [u_off, u_off + u_count) with a pattern of u_size words. */
static const char *index_cs =
    "#version 310 es\n"
    "layout(local_size_x = 64) in;\n"
    "layout(std430, binding = 0) readonly buffer Src { uint src[]; };\n"
    "layout(std430, binding = 1) buffer Dst { uint dst[]; };\n"
    "uniform uint u_kernel, u_off, u_count, u_size, u_restart, u_restart_on, u_first, u_mode, u_points;\n"
    "uniform uvec4 u_pattern;\n"
    "uint fetch(uint i) {\n"
    "  if (u_size == 0u) return u_first + i;\n"
    "  uint b = u_off + i * u_size;\n"
    "  uint w = src[b >> 2u];\n"
    "  if (u_size == 4u) return w;\n"
    "  uint v = w >> ((b & 3u) * 8u);\n"
    "  return u_size == 2u ? v & 0xffffu : v & 0xffu;\n"
    "}\n"
    "void main() {\n"
    "  uint g = gl_GlobalInvocationID.x;\n"
    "  if (u_kernel == 0u) {\n"
    "    uint per = 4u / u_size;\n"
    "    uint bits = u_size * 8u;\n"
    "    uint mask = u_size == 4u ? 0xffffffffu : (1u << bits) - 1u;\n"
    "    if (g * per >= u_count) return;\n"
    "    uint word = 0u;\n"
    "    for (uint k = 0u; k < per; k++) {\n"
    "      uint i = g * per + k;\n"
    "      if (i >= u_count) break;\n"
    "      uint v = fetch(i);\n"
    "      if (v == u_restart) v = mask;\n"
    "      word |= v << (k * bits);\n"
    "    }\n"
    "    dst[g] = word;\n"
    "  } else if (u_kernel == 1u) {\n"
    "    if (g >= u_count) return;\n"
    "    uint i0 = u_mode == 0u ? 3u * g : u_mode == 1u ? g : 0u;\n"
    "    uint i1 = u_mode == 0u ? 3u * g + 1u : g + 1u;\n"
    "    uint i2 = u_mode == 0u ? 3u * g + 2u : g + 2u;\n"
    "    uint a = fetch(i0), b = fetch(i1), c = fetch(i2);\n"
    "    if (u_restart_on != 0u && (a == u_restart || b == u_restart || c == u_restart)) {\n"
    "      uint s = a == u_restart ? (b == u_restart ? c : b) : a;\n"
    "      a = s; b = s; c = s;\n"
    "    }\n"
    "    if (u_points != 0u) {\n"
    "      dst[3u * g] = a; dst[3u * g + 1u] = b; dst[3u * g + 2u] = c;\n"
    "    } else {\n"
    "      uint o = 6u * g;\n"
    "      dst[o] = a; dst[o + 1u] = b; dst[o + 2u] = b;\n"
    "      dst[o + 3u] = c; dst[o + 4u] = c; dst[o + 5u] = a;\n"
    "    }\n"
    "  } else {\n"
    "    if (g >= u_count) return;\n"
    "    dst[u_off + g] = u_pattern[g % u_size];\n"
    "  }\n"
    "}\n";

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static GLuint program;
static bool failed;
static struct {
    GLint kernel, off, count, size, restart, restart_on, first, mode, points, pattern;
} loc;

bool gl4a_compute_available(void)
{
    return gl4a_es.glDispatchCompute && (gl4a_caps.es_major > 3 || gl4a_caps.es_minor >= 1) &&
           gl4a_env_bool("GL4ALL_COMPUTE_EMULATION", true);
}

static GLuint get_program(void)
{
    pthread_mutex_lock(&lock);
    if (!program && !failed) {
        if (!gl4a_validate_essl(GL_COMPUTE_SHADER, index_cs))
            GL4A_ERROR("internal compute shader is not valid GLSL ES");
        GLuint s = gl4a_es.glCreateShader(GL_COMPUTE_SHADER);
        gl4a_es.glShaderSource(s, 1, &index_cs, NULL);
        gl4a_es.glCompileShader(s);
        GLint ok = 0;
        gl4a_es.glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[1024];
            gl4a_es.glGetShaderInfoLog(s, sizeof(log), NULL, log);
            GL4A_ERROR("internal compute shader failed: %s", log);
        }
        GLuint p = gl4a_es.glCreateProgram();
        gl4a_es.glAttachShader(p, s);
        gl4a_es.glLinkProgram(p);
        gl4a_es.glDeleteShader(s);
        gl4a_es.glGetProgramiv(p, GL_LINK_STATUS, &ok);
        if (ok) {
            GL4A_DEBUG("compute emulation program ready (driver program %u)", p);
            program = p;
            loc.kernel = gl4a_es.glGetUniformLocation(p, "u_kernel");
            loc.off = gl4a_es.glGetUniformLocation(p, "u_off");
            loc.count = gl4a_es.glGetUniformLocation(p, "u_count");
            loc.size = gl4a_es.glGetUniformLocation(p, "u_size");
            loc.restart = gl4a_es.glGetUniformLocation(p, "u_restart");
            loc.restart_on = gl4a_es.glGetUniformLocation(p, "u_restart_on");
            loc.first = gl4a_es.glGetUniformLocation(p, "u_first");
            loc.mode = gl4a_es.glGetUniformLocation(p, "u_mode");
            loc.points = gl4a_es.glGetUniformLocation(p, "u_points");
            loc.pattern = gl4a_es.glGetUniformLocation(p, "u_pattern");
        } else {
            GL4A_ERROR("internal compute program failed to link; using CPU fallbacks");
            gl4a_es.glDeleteProgram(p);
            failed = true;
        }
    }
    GLuint p = program;
    pthread_mutex_unlock(&lock);
    return p;
}

/* Runs the kernel with src bound to binding 0 and dst to binding 1, then puts
 * back the application's program and storage buffer bindings. */
static void dispatch(struct gl4a_context *ctx, GLuint prog, GLuint src, GLuint dst, GLuint groups)
{
    gl4a_es.glUseProgram(prog);
    if (src)
        gl4a_es.glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 0, src);
    gl4a_es.glBindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, dst);
    gl4a_es.glDispatchCompute(groups, 1, 1);
    gl4a_es.glUseProgram(ctx->es_program);
    for (GLuint i = 0; i < 2; i++) {
        const struct gl4a_range *r = &ctx->ssbo[i];
        if (r->buffer && r->size)
            gl4a_es.glBindBufferRange(GL_SHADER_STORAGE_BUFFER, i, r->buffer, r->offset, r->size);
        else
            gl4a_es.glBindBufferBase(GL_SHADER_STORAGE_BUFFER, i, r->buffer);
    }
    gl4a_es.glBindBuffer(GL_SHADER_STORAGE_BUFFER, ctx->shader_storage_buffer);
}

/* Grows the per-context output index buffer; leaves it bound as the element buffer. */
static void out_buffer(struct gl4a_context *ctx, GLsizeiptr bytes)
{
    if (!ctx->cs_index_buffer)
        gl4a_es.glGenBuffers(1, &ctx->cs_index_buffer);
    gl4a_es.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ctx->cs_index_buffer);
    if (bytes > ctx->cs_index_capacity || gl4a_caps.index_writes_respecify) {
        GLsizeiptr cap = bytes + bytes / 2 + 256;
        gl4a_es.glBufferData(GL_ELEMENT_ARRAY_BUFFER, cap, NULL, GL_DYNAMIC_COPY);
        ctx->cs_index_capacity = cap;
    }
}

/* The kernels read the index buffer as 32-bit words. When the indices end inside a
 * partial last word, that word runs past the buffer's end: drivers with strict bounds
 * checking (Mali Midgard) then read it as zero or drop the access, so such draws use
 * the CPU path instead. */
static bool src_words_in_bounds(GLuint ebo, GLintptr offset, GLsizei count, GLuint size)
{
    const struct gl4a_buffer *b = gl4a_buffer_get(ebo, false);
    GLintptr end = offset + (GLintptr)count * size;
    return b && ((end + 3) & ~(GLintptr)3) <= b->size;
}

bool gl4a_compute_restart_indices(struct gl4a_context *ctx, GLuint ebo, GLenum type,
                                  GLsizei count, GLintptr offset, GLuint restart)
{
    GLuint prog = get_program();
    if (!prog || count <= 0)
        return false;
    GLuint size = type == GL_UNSIGNED_BYTE ? 1 : type == GL_UNSIGNED_SHORT ? 2 : 4;
    if (offset % size || !src_words_in_bounds(ebo, offset, count, size))
        return false;
    GLuint words = ((GLuint)count * size + 3) / 4;
    out_buffer(ctx, (GLsizeiptr)words * 4);
    gl4a_es.glProgramUniform1ui(prog, loc.kernel, 0);
    gl4a_es.glProgramUniform1ui(prog, loc.off, (GLuint)offset);
    gl4a_es.glProgramUniform1ui(prog, loc.count, (GLuint)count);
    gl4a_es.glProgramUniform1ui(prog, loc.size, size);
    gl4a_es.glProgramUniform1ui(prog, loc.restart, restart);
    GL4A_TRACE("restart index rewrite on the GPU: %d indices", count);
    dispatch(ctx, prog, ebo, ctx->cs_index_buffer, (words + 63) / 64);
    gl4a_es.glMemoryBarrier(GL_ELEMENT_ARRAY_BARRIER_BIT);
    return true;
}

GLsizei gl4a_compute_wire_indices(struct gl4a_context *ctx, GLenum mode, bool points, GLint first,
                                  GLsizei count, GLuint ebo, GLenum type, GLintptr offset,
                                  bool restart_on, GLuint restart)
{
    GLuint prog = get_program();
    if (!prog)
        return -1;
    GLuint size = !type ? 0 : type == GL_UNSIGNED_BYTE ? 1 : type == GL_UNSIGNED_SHORT ? 2 : 4;
    if (size && (offset % size || !src_words_in_bounds(ebo, offset, count, size)))
        return -1;
    GLsizei tris = mode == GL_TRIANGLES ? count / 3 : count >= 3 ? count - 2 : 0;
    if (tris <= 0)
        return 0;
    GLuint per = points ? 3 : 6;
    out_buffer(ctx, (GLsizeiptr)tris * per * 4);
    gl4a_es.glProgramUniform1ui(prog, loc.kernel, 1);
    gl4a_es.glProgramUniform1ui(prog, loc.off, (GLuint)offset);
    gl4a_es.glProgramUniform1ui(prog, loc.count, (GLuint)tris);
    gl4a_es.glProgramUniform1ui(prog, loc.size, size);
    gl4a_es.glProgramUniform1ui(prog, loc.restart, restart);
    gl4a_es.glProgramUniform1ui(prog, loc.restart_on, restart_on);
    gl4a_es.glProgramUniform1ui(prog, loc.first, (GLuint)first);
    gl4a_es.glProgramUniform1ui(prog, loc.mode,
                                mode == GL_TRIANGLES ? 0 : mode == GL_TRIANGLE_STRIP ? 1 : 2);
    gl4a_es.glProgramUniform1ui(prog, loc.points, points);
    GL4A_TRACE("wireframe indices on the GPU: %d triangles", tris);
    /* arrays have no source buffer; bind the output so binding 0 is valid */
    dispatch(ctx, prog, ebo ? ebo : ctx->cs_index_buffer, ctx->cs_index_buffer,
             ((GLuint)tris + 63) / 64);
    gl4a_es.glMemoryBarrier(GL_ELEMENT_ARRAY_BARRIER_BIT);
    return (GLsizei)(tris * per);
}

bool gl4a_compute_fill_buffer(struct gl4a_context *ctx, GLuint buffer, GLintptr offset,
                              GLsizeiptr size, const void *pattern, int pattern_bytes)
{
    if (offset % 4 || size % 4 || size <= 0)
        return false;
    GLuint words[4] = { 0 }, n;
    switch (pattern_bytes) {
    case 1:
    case 2: {
        uint8_t *b = (uint8_t *)words;
        for (int i = 0; i < 4; i++)
            b[i] = ((const uint8_t *)pattern)[i % pattern_bytes];
        n = 1;
        break;
    }
    case 4: case 8: case 12: case 16:
        memcpy(words, pattern, pattern_bytes);
        n = (GLuint)pattern_bytes / 4;
        break;
    default:
        return false;
    }
    GLuint prog = get_program();
    if (!prog)
        return false;
    GLuint count = (GLuint)(size / 4);
    gl4a_es.glProgramUniform1ui(prog, loc.kernel, 2);
    gl4a_es.glProgramUniform1ui(prog, loc.off, (GLuint)(offset / 4));
    gl4a_es.glProgramUniform1ui(prog, loc.count, count);
    gl4a_es.glProgramUniform1ui(prog, loc.size, n);
    gl4a_es.glProgramUniform4uiv(prog, loc.pattern, 1, words);
    GL4A_TRACE("buffer %u clear on the GPU: %u words", buffer, count);
    dispatch(ctx, prog, buffer, buffer, (count + 63) / 64);
    /* the clear must be visible to every later use of the buffer */
    gl4a_es.glMemoryBarrier(GL_ALL_BARRIER_BITS);
    return true;
}
