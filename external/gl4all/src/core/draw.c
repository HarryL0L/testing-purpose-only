/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Draw calls: primitive restart, base vertex/instance emulation, multi-draw,
 * conditional rendering, polygon mode emulation, transform feedback draws. */
#include "gl4a_internal.h"
#include "compat/compat.h"

#include <string.h>
#include <time.h>
#include "helpers.h"

#include <stdlib.h>
#include <string.h>

static __thread bool es_restart_on;    /* ES PRIMITIVE_RESTART_FIXED_INDEX state */
static __thread struct gl4a_context *es_restart_ctx;

bool gl4a_conditional_skip(struct gl4a_context *ctx);

static GLuint type_max(GLenum type)
{
    return type == GL_UNSIGNED_BYTE ? 0xFFu : type == GL_UNSIGNED_SHORT ? 0xFFFFu : 0xFFFFFFFFu;
}

static int type_size(GLenum type)
{
    return type == GL_UNSIGNED_BYTE ? 1 : type == GL_UNSIGNED_SHORT ? 2 : 4;
}

static void set_es_restart(struct gl4a_context *ctx, bool on)
{
    if (es_restart_ctx != ctx) {
        es_restart_ctx = ctx;
        es_restart_on = !on; /* force */
    }
    if (on != es_restart_on) {
        if (on)
            gl4a_es.glEnable(GL4A_ES_PRIMITIVE_RESTART_FIXED_INDEX);
        else
            gl4a_es.glDisable(GL4A_ES_PRIMITIVE_RESTART_FIXED_INDEX);
        es_restart_on = on;
    }
}

/* Common work before any draw. Returns false if the draw must be skipped. */
static bool polygon_mode_emulated(struct gl4a_context *ctx, GLenum mode);

unsigned gl4a_draw_count; /* for GL4ALL_PROFILE */

static int profile_draws = -1;

void gl4a_profile_mark(struct gl4a_context *ctx, const char *next)
{
    enum { MAX = 128 };
    static struct { char name[96]; double ms; unsigned n; } tab[MAX];
    static int ntab;
    static char cur[96] = "(start)";
    static double t_prev, t_report;
    static unsigned frames;
    gl4a_es.glFinish();
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double t = ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
    if (t_prev) {
        int i = 0;
        while (i < ntab && strcmp(tab[i].name, cur) != 0)
            i++;
        if (i == ntab && ntab < MAX)
            snprintf(tab[ntab++].name, sizeof(tab[0].name), "%s", cur);
        if (i < MAX) {
            tab[i].ms += t - t_prev;
            tab[i].n++;
        }
    } else {
        t_report = t;
    }
    if (!next) {
        frames++;
        next = "(swap until first draw)";
        if (t - t_report > 3000.0) {
            /* sort by time, print the top entries */
            for (int a = 0; a < ntab; a++)
                for (int b = a + 1; b < ntab; b++)
                    if (tab[b].ms > tab[a].ms) {
                        __typeof__(tab[0]) x = tab[a];
                        tab[a] = tab[b];
                        tab[b] = x;
                    }
            GL4A_INFO("draw profile over %u frames (ms per frame, draws per frame):", frames);
            for (int a = 0; a < ntab && a < 15; a++)
                GL4A_INFO("  %8.2f ms %6.1f  %s", tab[a].ms / frames, (double)tab[a].n / frames,
                          tab[a].name);
            ntab = 0;
            frames = 0;
            t_report = t;
        }
    }
    snprintf(cur, sizeof(cur), "%s", next);
    clock_gettime(CLOCK_MONOTONIC, &ts);
    t_prev = ts.tv_sec * 1e3 + ts.tv_nsec / 1e6; /* exclude the bookkeeping */
    (void)ctx;
}

static inline bool pre_draw(struct gl4a_context *ctx, GLenum mode)
{
    gl4a_draw_count++;
    if (GL4A_UNLIKELY(profile_draws)) {
        if (profile_draws < 0)
            profile_draws = gl4a_env_bool("GL4ALL_PROFILE_DRAWS", false);
        if (profile_draws)
            gl4a_profile_mark(ctx, gl4a_program_label(ctx));
    }
    if (GL4A_UNLIKELY(gl4a_conditional_skip(ctx)))
        return false;
    static int skip = -2; /* GL4ALL_SKIP_PROGRAM: profiling aid, drops one program's draws */
    if (GL4A_UNLIKELY(skip == -2)) {
        const char *v = gl4a_getenv("GL4ALL_SKIP_PROGRAM");
        skip = v ? atoi(v) : -1;
    }
    if (GL4A_UNLIKELY(skip >= 0) && ctx->bound_program && (int)gl4a_program_name(ctx) == skip)
        return false;
    if (GL4A_UNLIKELY(ctx->polygon_mode != GL_FILL) && polygon_mode_emulated(ctx, mode))
        mode = ctx->polygon_mode == GL_POINT ? GL_POINTS : GL_LINES;
    gl4a_program_before_draw(ctx, mode);
    return true;
}

/* ------------------------------------------------------------ index rewriting */

/* Primitive restart with a non-fixed index: copy the indices into a scratch
 * element buffer, replacing the restart index by the type's maximum value. */
struct index_override {
    bool active;
    GLint prev_ebo;
    const void *indices;
};

/* ES refuses program changes while transform feedback captures, so draws inside
 * glBeginTransformFeedback cannot rewrite indices with a compute shader. */
static bool tf_capturing(void)
{
    GLint active = 0, paused = 0;
    gl4a_es.glGetIntegerv(GL_TRANSFORM_FEEDBACK_ACTIVE, &active);
    if (!active)
        return false;
    gl4a_es.glGetIntegerv(GL_TRANSFORM_FEEDBACK_PAUSED, &paused);
    return !paused;
}

static void restart_override(struct gl4a_context *ctx, GLenum type, GLsizei count,
                             const void **indices, struct index_override *ov)
{
    ov->active = false;
    if (!ctx->primitive_restart || ctx->primitive_restart_fixed) {
        set_es_restart(ctx, ctx->primitive_restart_fixed);
        return;
    }
    GLuint idx = ctx->primitive_restart_index;
    GLuint max = type_max(type);
    if ((idx & max) == max || idx > max) {
        /* index equals the fixed value (or can never match: no restart) */
        set_es_restart(ctx, idx == max || (idx & max) == max);
        if (idx > max && (idx & max) != max)
            set_es_restart(ctx, false);
        return;
    }
    GLint ebo = 0;
    gl4a_es.glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &ebo);
    if (ebo && gl4a_compute_available() && !tf_capturing() &&
        gl4a_compute_restart_indices(ctx, ebo, type, count, (GLintptr)*indices, idx)) {
        ov->active = true;
        ov->prev_ebo = ebo;
        *indices = NULL;
        set_es_restart(ctx, true);
        return;
    }
    int sz = type_size(type);
    size_t bytes = (size_t)count * sz;
    void *tmp = gl4a_scratch(ctx, bytes);
    if (ebo) {
        void *p = gl4a_es.glMapBufferRange(GL_ELEMENT_ARRAY_BUFFER, (GLintptr)*indices, bytes,
                                           GL_MAP_READ_BIT);
        if (!p)
            return;
        memcpy(tmp, p, bytes);
        gl4a_es.glUnmapBuffer(GL_ELEMENT_ARRAY_BUFFER);
    } else {
        memcpy(tmp, *indices, bytes);
    }
    for (GLsizei i = 0; i < count; i++) {
        if (sz == 1) {
            uint8_t *v = (uint8_t *)tmp + i;
            if (*v == idx) *v = 0xFF;
        } else if (sz == 2) {
            uint16_t *v = (uint16_t *)tmp + i;
            if (*v == idx) *v = 0xFFFF;
        } else {
            uint32_t *v = (uint32_t *)tmp + i;
            if (*v == idx) *v = 0xFFFFFFFF;
        }
    }
    if (!ctx->helper_buffer)
        gl4a_es.glGenBuffers(1, &ctx->helper_buffer);
    gl4a_es.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ctx->helper_buffer);
    gl4a_es.glBufferData(GL_ELEMENT_ARRAY_BUFFER, bytes, tmp, GL_STREAM_DRAW);
    ov->active = true;
    ov->prev_ebo = ebo;
    *indices = NULL;
    set_es_restart(ctx, true);
}

static void restart_restore(struct index_override *ov)
{
    if (ov->active)
        gl4a_es.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ov->prev_ebo);
}

/* ------------------------------------------------------------ binding offsets */

/* Emulates baseVertex / baseInstance by offsetting vertex buffer bindings
 * (requires ES 3.1 vertex attrib binding queries). */
struct binding_shift {
    int n;
    struct { GLuint index; GLint buffer; GLint64 offset; GLint stride; } saved[16];
};

static bool shift_bindings(struct gl4a_context *ctx, GLint base_vertex, GLuint base_instance,
                           struct binding_shift *bs)
{
    bs->n = 0;
    if (!base_vertex && !base_instance)
        return true;
    if (!gl4a_es.glBindVertexBuffer) {
        GL4A_WARN_ONCE("base vertex/instance emulation needs ES 3.1");
        return false;
    }
    GLint max_bindings = 16;
    gl4a_es.glGetIntegerv(GL_MAX_VERTEX_ATTRIB_BINDINGS, &max_bindings);
    if (max_bindings > 16)
        max_bindings = 16;
    /* Only bindings referenced by enabled attributes matter. */
    bool used[16] = { false };
    for (GLint a = 0; a < gl4a_caps.max_vertex_attribs; a++) {
        GLint en = 0, b = 0;
        gl4a_es.glGetVertexAttribiv(a, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &en);
        if (!en)
            continue;
        gl4a_es.glGetVertexAttribiv(a, GL_VERTEX_ATTRIB_BINDING, &b);
        if (b >= 0 && b < 16)
            used[b] = true;
    }
    for (GLint b = 0; b < max_bindings; b++) {
        if (!used[b])
            continue;
        GLint buffer = 0, stride = 0, divisor = 0;
        GLint64 offset = 0;
        gl4a_es.glGetIntegeri_v(GL_VERTEX_BINDING_BUFFER, b, &buffer);
        gl4a_es.glGetIntegeri_v(GL_VERTEX_BINDING_STRIDE, b, &stride);
        gl4a_es.glGetIntegeri_v(GL_VERTEX_BINDING_DIVISOR, b, &divisor);
        gl4a_es.glGetInteger64i_v(GL_VERTEX_BINDING_OFFSET, b, &offset);
        if (!buffer)
            continue;
        GLint64 delta = divisor ? (GLint64)(base_instance / divisor) * stride
                                : (GLint64)base_vertex * stride;
        if (!delta)
            continue;
        bs->saved[bs->n].index = b;
        bs->saved[bs->n].buffer = buffer;
        bs->saved[bs->n].offset = offset;
        bs->saved[bs->n].stride = stride;
        bs->n++;
        GLint64 o = offset + delta;
        if (o < 0) {
            GL4A_WARN_ONCE("negative base vertex offset cannot be emulated");
            o = 0;
        }
        gl4a_es.glBindVertexBuffer(b, buffer, (GLintptr)o, stride);
    }
    return true;
}

static void unshift_bindings(struct binding_shift *bs)
{
    for (int i = 0; i < bs->n; i++)
        gl4a_es.glBindVertexBuffer(bs->saved[i].index, bs->saved[i].buffer,
                                   (GLintptr)bs->saved[i].offset, bs->saved[i].stride);
}

/* ------------------------------------------------------------ polygon mode */

/* Checks the arguments of multi-draw commands, which walk application arrays that
 * negative tests may leave NULL before the driver would see a bad mode or type. */
static bool multi_draw_valid(struct gl4a_context *ctx, GLenum mode, bool indexed, GLenum type,
                             GLsizei drawcount)
{
    switch (mode) {
    case GL_POINTS: case GL_LINES: case GL_LINE_LOOP: case GL_LINE_STRIP: case GL_TRIANGLES:
    case GL_TRIANGLE_STRIP: case GL_TRIANGLE_FAN: case GL_LINES_ADJACENCY:
    case GL_LINE_STRIP_ADJACENCY: case GL_TRIANGLES_ADJACENCY:
    case GL_TRIANGLE_STRIP_ADJACENCY: case GL_PATCHES:
        break;
    default:
        gl4a_set_error(ctx, GL_INVALID_ENUM, "multi-draw: mode %s", gl4a_enum_str(mode));
        return false;
    }
    if (indexed && type != GL_UNSIGNED_BYTE && type != GL_UNSIGNED_SHORT && type != GL_UNSIGNED_INT) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "multi-draw: type %s", gl4a_enum_str(type));
        return false;
    }
    if (drawcount < 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "multi-draw: drawcount %d", drawcount);
        return false;
    }
    return true;
}

static bool is_triangle_mode(GLenum mode)
{
    return mode == GL_TRIANGLES || mode == GL_TRIANGLE_STRIP || mode == GL_TRIANGLE_FAN;
}

/* Builds a line or point index list for triangle primitives (polygon mode
 * emulation without NV_polygon_mode). src_indices may be NULL for arrays. */
static GLsizei build_wire_indices(GLenum mode, GLenum pmode, GLsizei count, GLint first,
                                  const uint32_t *src, uint32_t **out)
{
    GLsizei tris = mode == GL_TRIANGLES ? count / 3 : count >= 3 ? count - 2 : 0;
    uint32_t *o = malloc(sizeof(uint32_t) * (size_t)(tris * 6 + 1));
    GLsizei n = 0;
    for (GLsizei t = 0; t < tris; t++) {
        GLsizei i0, i1, i2;
        if (mode == GL_TRIANGLES) {
            i0 = 3 * t; i1 = 3 * t + 1; i2 = 3 * t + 2;
        } else if (mode == GL_TRIANGLE_STRIP) {
            i0 = t; i1 = t + 1; i2 = t + 2;
        } else {
            i0 = 0; i1 = t + 1; i2 = t + 2;
        }
        uint32_t a = src ? src[i0] : (uint32_t)(first + i0);
        uint32_t b = src ? src[i1] : (uint32_t)(first + i1);
        uint32_t c = src ? src[i2] : (uint32_t)(first + i2);
        if (pmode == GL_LINE) {
            o[n++] = a; o[n++] = b;
            o[n++] = b; o[n++] = c;
            o[n++] = c; o[n++] = a;
        } else {
            o[n++] = a; o[n++] = b; o[n++] = c;
        }
    }
    *out = o;
    return n;
}

static bool polygon_mode_emulated(struct gl4a_context *ctx, GLenum mode)
{
    return ctx->polygon_mode != GL_FILL && !gl4a_caps.polygon_mode && is_triangle_mode(mode);
}

static void draw_wire(struct gl4a_context *ctx, GLenum mode, GLint first, GLsizei count,
                      GLenum type, const void *indices, GLsizei instances, GLint basevertex)
{
    GLint cur_ebo = 0;
    gl4a_es.glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &cur_ebo);
    if ((cur_ebo || !type) && gl4a_compute_available() && !tf_capturing()) {
        bool restart_on = type && ctx->primitive_restart;
        GLuint restart = ctx->primitive_restart_fixed ? type_max(type) : ctx->primitive_restart_index;
        GLsizei n = gl4a_compute_wire_indices(ctx, mode, ctx->polygon_mode == GL_POINT, first, count,
                                              type ? cur_ebo : 0, type, (GLintptr)indices,
                                              restart_on || (type && ctx->primitive_restart_fixed),
                                              restart);
        if (n >= 0) {
            struct binding_shift bs;
            shift_bindings(ctx, basevertex, 0, &bs);
            set_es_restart(ctx, false);
            if (n)
                gl4a_es.glDrawElementsInstanced(ctx->polygon_mode == GL_LINE ? GL_LINES : GL_POINTS,
                                                n, GL_UNSIGNED_INT, NULL, instances);
            unshift_bindings(&bs);
            gl4a_es.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, cur_ebo);
            return;
        }
    }
    uint32_t *src = NULL;
    if (type) {
        GLint ebo = cur_ebo;
        int sz = type_size(type);
        const uint8_t *p = indices;
        if (ebo)
            p = gl4a_es.glMapBufferRange(GL_ELEMENT_ARRAY_BUFFER, (GLintptr)indices,
                                         (GLsizeiptr)count * sz, GL_MAP_READ_BIT);
        if (!p)
            return;
        src = malloc(sizeof(uint32_t) * count);
        for (GLsizei i = 0; i < count; i++)
            src[i] = sz == 1 ? p[i] : sz == 2 ? ((const uint16_t *)p)[i] : ((const uint32_t *)p)[i];
        if (ebo)
            gl4a_es.glUnmapBuffer(GL_ELEMENT_ARRAY_BUFFER);
    }
    uint32_t *wire;
    GLsizei n = build_wire_indices(mode, ctx->polygon_mode, count, first, src, &wire);
    free(src);
    GLint prev_ebo = 0;
    gl4a_es.glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &prev_ebo);
    if (!ctx->helper_buffer)
        gl4a_es.glGenBuffers(1, &ctx->helper_buffer);
    gl4a_es.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ctx->helper_buffer);
    gl4a_es.glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(uint32_t) * n, wire, GL_STREAM_DRAW);
    free(wire);
    GLenum m = ctx->polygon_mode == GL_LINE ? GL_LINES : GL_POINTS;
    struct binding_shift bs;
    shift_bindings(ctx, basevertex, 0, &bs);
    set_es_restart(ctx, false);
    gl4a_es.glDrawElementsInstanced(m, n, GL_UNSIGNED_INT, NULL, instances);
    unshift_bindings(&bs);
    gl4a_es.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, prev_ebo);
}

/* ------------------------------------------------------------ core draws */

static void draw_arrays(struct gl4a_context *ctx, GLenum mode, GLint first, GLsizei count,
                        GLsizei instances, GLuint base_instance)
{
    GL4A_TRACE("draw arrays %s first %d count %d instances %d (%s)", gl4a_enum_str(mode), first,
               count, instances, gl4a_program_label(ctx));
    if (GL4A_UNLIKELY(ctx->list_mode) &&
        gl4a_compat_list_draw(ctx, mode, first, count, GL_NONE, NULL, 0))
        return;
    if (GL4A_UNLIKELY(mode >= GL_QUADS && mode <= GL_POLYGON) &&
        gl4a_compat_draw_arrays(ctx, mode, first, count, instances))
        return;
    /* ES restricts fixed-index restart to indexed draws, but Mali also applies it to
     * array draws (transform feedback after a restarted draw loses primitives) */
    set_es_restart(ctx, false);
    static int skip_count = -2; /* GL4ALL_SKIP_COUNT: profiling aid */
    if (GL4A_UNLIKELY(skip_count == -2)) {
        const char *v = gl4a_getenv("GL4ALL_SKIP_COUNT");
        skip_count = v ? atoi(v) : -1;
    }
    if (GL4A_UNLIKELY(skip_count >= 0) && count == skip_count)
        return;
    if (!pre_draw(ctx, mode))
        return;
    gl4a_program_draw_params(ctx, 0, base_instance, ctx->draw_id, -1, false);
    if (GL4A_UNLIKELY(polygon_mode_emulated(ctx, mode))) {
        struct binding_shift bs;
        shift_bindings(ctx, 0, base_instance, &bs);
        draw_wire(ctx, mode, first, count, 0, NULL, instances, 0);
        unshift_bindings(&bs);
        return;
    }
    if (base_instance) {
        if (gl4a_es.glDrawArraysInstancedBaseInstanceEXT) {
            gl4a_es.glDrawArraysInstancedBaseInstanceEXT(mode, first, count, instances,
                                                         base_instance);
            return;
        }
        struct binding_shift bs;
        shift_bindings(ctx, 0, base_instance, &bs);
        gl4a_es.glDrawArraysInstanced(mode, first, count, instances);
        unshift_bindings(&bs);
        return;
    }
    if (instances == 1)
        gl4a_es.glDrawArrays(mode, first, count);
    else
        gl4a_es.glDrawArraysInstanced(mode, first, count, instances);
}

static void draw_elements(struct gl4a_context *ctx, GLenum mode, GLsizei count, GLenum type,
                          const void *indices, GLsizei instances, GLint base_vertex,
                          GLuint base_instance, GLuint start, GLuint end, bool ranged)
{
    GL4A_TRACE("draw elements %s count %d instances %d (%s)", gl4a_enum_str(mode), count, instances,
               gl4a_program_label(ctx));
    if (GL4A_UNLIKELY(ctx->list_mode) &&
        gl4a_compat_list_draw(ctx, mode, 0, count, type, indices, base_vertex))
        return;
    if (GL4A_UNLIKELY(mode >= GL_QUADS && mode <= GL_POLYGON) &&
        gl4a_compat_draw_elements(ctx, mode, count, type, indices, instances, base_vertex))
        return;
    if (!pre_draw(ctx, mode))
        return;
    gl4a_program_draw_params(ctx, base_vertex, base_instance, ctx->draw_id, -1, true);
    if (GL4A_UNLIKELY(polygon_mode_emulated(ctx, mode))) {
        struct binding_shift bs;
        shift_bindings(ctx, 0, base_instance, &bs);
        draw_wire(ctx, mode, 0, count, type, indices, instances, base_vertex);
        unshift_bindings(&bs);
        return;
    }
    struct index_override ov;
    restart_override(ctx, type, count, &indices, &ov);
    if (base_instance && gl4a_es.glDrawElementsInstancedBaseVertexBaseInstanceEXT) {
        gl4a_es.glDrawElementsInstancedBaseVertexBaseInstanceEXT(mode, count, type, indices,
                                                                 instances, base_vertex,
                                                                 base_instance);
    } else if (base_instance || (base_vertex && !gl4a_es.glDrawElementsInstancedBaseVertex)) {
        /* base vertex natively when possible (gl_VertexID includes it), base
         * instance by offsetting instanced bindings */
        bool native_bv = base_vertex && gl4a_es.glDrawElementsInstancedBaseVertex;
        struct binding_shift bs;
        shift_bindings(ctx, native_bv ? 0 : base_vertex, base_instance, &bs);
        if (native_bv)
            gl4a_es.glDrawElementsInstancedBaseVertex(mode, count, type, indices, instances,
                                                      base_vertex);
        else
            gl4a_es.glDrawElementsInstanced(mode, count, type, indices, instances);
        unshift_bindings(&bs);
    } else if (base_vertex) {
        if (ranged && gl4a_es.glDrawRangeElementsBaseVertex && instances == 1)
            gl4a_es.glDrawRangeElementsBaseVertex(mode, start, end, count, type, indices,
                                                  base_vertex);
        else
            gl4a_es.glDrawElementsInstancedBaseVertex(mode, count, type, indices, instances,
                                                      base_vertex);
    } else if (instances != 1) {
        gl4a_es.glDrawElementsInstanced(mode, count, type, indices, instances);
    } else if (ranged && !ov.active) {
        gl4a_es.glDrawRangeElements(mode, start, end, count, type, indices);
    } else {
        gl4a_es.glDrawElements(mode, count, type, indices);
    }
    restart_restore(&ov);
}

void GL4A_APIENTRY glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
    GET_CTX();
    draw_arrays(ctx, mode, first, count, 1, 0);
}

void GL4A_APIENTRY glDrawArraysInstanced(GLenum mode, GLint first, GLsizei count,
                                         GLsizei instancecount)
{
    GET_CTX();
    draw_arrays(ctx, mode, first, count, instancecount, 0);
}

void GL4A_APIENTRY glDrawArraysInstancedBaseInstance(GLenum mode, GLint first, GLsizei count,
                                                     GLsizei instancecount, GLuint baseinstance)
{
    GET_CTX();
    draw_arrays(ctx, mode, first, count, instancecount, baseinstance);
}

void GL4A_APIENTRY glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
    GET_CTX();
    draw_elements(ctx, mode, count, type, indices, 1, 0, 0, 0, 0, false);
}

void GL4A_APIENTRY glDrawRangeElements(GLenum mode, GLuint start, GLuint end, GLsizei count,
                                       GLenum type, const void *indices)
{
    GET_CTX();
    draw_elements(ctx, mode, count, type, indices, 1, 0, 0, start, end, true);
}

void GL4A_APIENTRY glDrawElementsInstanced(GLenum mode, GLsizei count, GLenum type,
                                           const void *indices, GLsizei instancecount)
{
    GET_CTX();
    draw_elements(ctx, mode, count, type, indices, instancecount, 0, 0, 0, 0, false);
}

void GL4A_APIENTRY glDrawElementsBaseVertex(GLenum mode, GLsizei count, GLenum type,
                                            const void *indices, GLint basevertex)
{
    GET_CTX();
    draw_elements(ctx, mode, count, type, indices, 1, basevertex, 0, 0, 0, false);
}

void GL4A_APIENTRY glDrawRangeElementsBaseVertex(GLenum mode, GLuint start, GLuint end,
                                                 GLsizei count, GLenum type,
                                                 const void *indices, GLint basevertex)
{
    GET_CTX();
    draw_elements(ctx, mode, count, type, indices, 1, basevertex, 0, start, end, true);
}

void GL4A_APIENTRY glDrawElementsInstancedBaseVertex(GLenum mode, GLsizei count, GLenum type,
                                                     const void *indices, GLsizei instancecount,
                                                     GLint basevertex)
{
    GET_CTX();
    draw_elements(ctx, mode, count, type, indices, instancecount, basevertex, 0, 0, 0, false);
}

void GL4A_APIENTRY glDrawElementsInstancedBaseInstance(GLenum mode, GLsizei count, GLenum type,
                                                       const void *indices,
                                                       GLsizei instancecount,
                                                       GLuint baseinstance)
{
    GET_CTX();
    draw_elements(ctx, mode, count, type, indices, instancecount, 0, baseinstance, 0, 0, false);
}

void GL4A_APIENTRY glDrawElementsInstancedBaseVertexBaseInstance(
    GLenum mode, GLsizei count, GLenum type, const void *indices, GLsizei instancecount,
    GLint basevertex, GLuint baseinstance)
{
    GET_CTX();
    draw_elements(ctx, mode, count, type, indices, instancecount, basevertex, baseinstance, 0,
                  0, false);
}

void GL4A_APIENTRY glMultiDrawArrays(GLenum mode, const GLint *first, const GLsizei *count,
                                     GLsizei drawcount)
{
    GET_CTX();
    if (!multi_draw_valid(ctx, mode, false, 0, drawcount))
        return;
    for (GLsizei i = 0; i < drawcount; i++)
        if (count[i] > 0) {
            ctx->draw_id = i;
                draw_arrays(ctx, mode, first[i], count[i], 1, 0);
        }
    ctx->draw_id = 0;
}

void GL4A_APIENTRY glMultiDrawElements(GLenum mode, const GLsizei *count, GLenum type,
                                       const void *const *indices, GLsizei drawcount)
{
    GET_CTX();
    if (!multi_draw_valid(ctx, mode, true, type, drawcount))
        return;
    for (GLsizei i = 0; i < drawcount; i++)
        if (count[i] > 0) {
            ctx->draw_id = i;
                draw_elements(ctx, mode, count[i], type, indices[i], 1, 0, 0, 0, 0, false);
        }
    ctx->draw_id = 0;
}

void GL4A_APIENTRY glMultiDrawElementsBaseVertex(GLenum mode, const GLsizei *count, GLenum type,
                                                 const void *const *indices, GLsizei drawcount,
                                                 const GLint *basevertex)
{
    GET_CTX();
    if (!multi_draw_valid(ctx, mode, true, type, drawcount))
        return;
    for (GLsizei i = 0; i < drawcount; i++)
        if (count[i] > 0) {
            ctx->draw_id = i;
            draw_elements(ctx, mode, count[i], type, indices[i], 1, basevertex ? basevertex[i] : 0,
                          0, 0, 0, false);
        }
    ctx->draw_id = 0;
}

/* ------------------------------------------------------------ indirect */

/* Without driver support for the baseInstance field of indirect commands
 * (zero in ES), the commands are read back and drawn directly (stalls). */
static bool indirect_needs_cpu(struct gl4a_context *ctx)
{
    if (!gl4a_caps.indirect_base_instance_probed) {
        gl4a_caps.indirect_base_instance = gl4a_probe_indirect_base_instance(ctx);
        gl4a_caps.indirect_base_instance_probed = 1;
    }
    /* the shader reads draw parameters of indirect draws through a texel buffer */
    if (!gl4a_caps.indirect_base_instance)
        return true;
    if (!gl4a_program_uses_draw_params(ctx))
        return false;
    struct gl4a_buffer *b = gl4a_buffer_get(ctx->draw_indirect_buffer, false);
    return !gl4a_caps.texture_buffer || (b && b->size > GL4A_INDIRECT_TBO_MAX_BYTES);
}

static void indirect_cpu(struct gl4a_context *ctx, GLenum mode, GLenum type, const void *indirect,
                         GLsizei drawcount, GLsizei stride)
{
    GLsizei words = type ? 5 : 4;
    size_t bytes = (size_t)(drawcount - 1) * stride + words * 4;
    const uint8_t *p = gl4a_es.glMapBufferRange(GL_DRAW_INDIRECT_BUFFER, (GLintptr)indirect,
                                                (GLsizeiptr)bytes, GL_MAP_READ_BIT);
    if (!p)
        return;
    uint8_t *copy = malloc(bytes);
    memcpy(copy, p, bytes);
    gl4a_es.glUnmapBuffer(GL_DRAW_INDIRECT_BUFFER);
    int sz = type ? type_size(type) : 0;
    for (GLsizei i = 0; i < drawcount; i++) {
        const GLuint *c = (const GLuint *)(copy + (size_t)i * stride);
        ctx->draw_id = i;
        if (!c[0] || !c[1])
            continue;
        if (type)
            draw_elements(ctx, mode, (GLsizei)c[0], type, (const void *)(uintptr_t)(c[2] * sz),
                          (GLsizei)c[1], (GLint)c[3], c[4], 0, 0, false);
        else
            draw_arrays(ctx, mode, (GLint)c[2], (GLsizei)c[0], (GLsizei)c[1], c[3]);
    }
    ctx->draw_id = 0;
    free(copy);
}

void GL4A_APIENTRY glDrawArraysIndirect(GLenum mode, const void *indirect)
{
    GET_CTX();
    if (GL4A_UNLIKELY(indirect_needs_cpu(ctx))) {
        indirect_cpu(ctx, mode, 0, indirect, 1, 16);
        return;
    }
    if (!pre_draw(ctx, mode))
        return;
    gl4a_program_draw_params(ctx, 0, 0, 0, (GLintptr)indirect, false);
    gl4a_es.glDrawArraysIndirect(mode, indirect);
}

void GL4A_APIENTRY glDrawElementsIndirect(GLenum mode, GLenum type, const void *indirect)
{
    GET_CTX();
    GL4A_TRACE("draw elements indirect %s at %ld (buffer %u)", gl4a_enum_str(mode),
               (long)(intptr_t)indirect, ctx->draw_indirect_buffer);
    if (GL4A_UNLIKELY(indirect_needs_cpu(ctx))) {
        indirect_cpu(ctx, mode, type, indirect, 1, 20);
        return;
    }
    if (!pre_draw(ctx, mode))
        return;
    set_es_restart(ctx, ctx->primitive_restart_fixed ||
                            (ctx->primitive_restart &&
                             ctx->primitive_restart_index == type_max(type)));
    gl4a_program_draw_params(ctx, 0, 0, 0, (GLintptr)indirect, true);
    gl4a_es.glDrawElementsIndirect(mode, type, indirect);
}

void GL4A_APIENTRY glMultiDrawArraysIndirect(GLenum mode, const void *indirect,
                                             GLsizei drawcount, GLsizei stride)
{
    GET_CTX();
    if (!stride)
        stride = 4 * sizeof(GLuint);
    if (drawcount <= 0)
        return;
    if (GL4A_UNLIKELY(indirect_needs_cpu(ctx))) {
        indirect_cpu(ctx, mode, 0, indirect, drawcount, stride);
        return;
    }
    if (!pre_draw(ctx, mode))
        return;
    if (gl4a_es.glMultiDrawArraysIndirectEXT && !gl4a_program_uses_draw_params(ctx)) {
        gl4a_es.glMultiDrawArraysIndirectEXT(mode, indirect, drawcount, stride);
        return;
    }
    for (GLsizei i = 0; i < drawcount; i++) {
        const void *cmd = (const void *)((uintptr_t)indirect + (size_t)i * stride);
        gl4a_program_draw_params(ctx, 0, 0, i, (GLintptr)cmd, false);
        gl4a_es.glDrawArraysIndirect(mode, cmd);
    }
}

void GL4A_APIENTRY glMultiDrawElementsIndirect(GLenum mode, GLenum type, const void *indirect,
                                               GLsizei drawcount, GLsizei stride)
{
    GET_CTX();
    GL4A_TRACE("multi draw elements indirect %s at %ld count %d stride %d (buffer %u)",
               gl4a_enum_str(mode), (long)(intptr_t)indirect, drawcount, stride,
               ctx->draw_indirect_buffer);
    if (!stride)
        stride = 5 * sizeof(GLuint);
    if (drawcount <= 0)
        return;
    if (GL4A_UNLIKELY(indirect_needs_cpu(ctx))) {
        indirect_cpu(ctx, mode, type, indirect, drawcount, stride);
        return;
    }
    if (!pre_draw(ctx, mode))
        return;
    set_es_restart(ctx, ctx->primitive_restart_fixed ||
                            (ctx->primitive_restart &&
                             ctx->primitive_restart_index == type_max(type)));
    if (gl4a_es.glMultiDrawElementsIndirectEXT && !gl4a_program_uses_draw_params(ctx)) {
        gl4a_es.glMultiDrawElementsIndirectEXT(mode, type, indirect, drawcount, stride);
        return;
    }
    for (GLsizei i = 0; i < drawcount; i++) {
        const void *cmd = (const void *)((uintptr_t)indirect + (size_t)i * stride);
        gl4a_program_draw_params(ctx, 0, 0, i, (GLintptr)cmd, true);
        gl4a_es.glDrawElementsIndirect(mode, type, cmd);
    }
}

void GL4A_APIENTRY glPrimitiveRestartIndex(GLuint index)
{
    GET_CTX();
    ctx->primitive_restart_index = index;
}

/* ------------------------------------------------------------ compute */

void GL4A_APIENTRY glDispatchCompute(GLuint x, GLuint y, GLuint z)
{
    GET_CTX();
    gl4a_draw_count++; /* buffers it reads count as in use (buffer shadows) */
    gl4a_program_before_draw(ctx, GL_NONE);
    if (!ctx->bound_program) /* a pipeline's compute stage: assume it writes buffers */
        gl4a_buffer_note_gpu_writes(ctx, true, true);
    gl4a_es.glDispatchCompute(x, y, z);
}

void GL4A_APIENTRY glDispatchComputeIndirect(GLintptr indirect)
{
    GET_CTX();
    gl4a_draw_count++; /* buffers it reads count as in use (buffer shadows) */
    gl4a_program_before_draw(ctx, GL_NONE);
    if (!ctx->bound_program) /* a pipeline's compute stage: assume it writes buffers */
        gl4a_buffer_note_gpu_writes(ctx, true, true);
    gl4a_es.glDispatchComputeIndirect(indirect);
}

/* ------------------------------------------------------------ transform feedback draws */

/* Records the primitive count of each transform feedback object through an
 * internal GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN query. */
struct tf_record {
    GLuint query;
    GLenum prim_mode;
    bool active;
};
static struct gl4a_map tf_records;
static pthread_mutex_t tf_lock = PTHREAD_MUTEX_INITIALIZER;
static __thread bool app_tf_query_active;

static GLuint current_tf(void)
{
    GLint v = 0;
    gl4a_es.glGetIntegerv(GL_TRANSFORM_FEEDBACK_BINDING, &v);
    return (GLuint)v;
}

static struct tf_record *tf_record(GLuint tf, bool create)
{
    uint32_t key = tf + 1; /* name 0 (default object) maps to key 1 */
    pthread_mutex_lock(&tf_lock);
    struct tf_record *r = gl4a_map_get(&tf_records, key);
    if (!r && create) {
        r = calloc(1, sizeof(*r));
        gl4a_map_put(&tf_records, key, r);
    }
    pthread_mutex_unlock(&tf_lock);
    return r;
}

void gl4a_note_app_tf_query(bool active)
{
    app_tf_query_active = active;
}

void GL4A_APIENTRY glBeginTransformFeedback(GLenum primitiveMode)
{
    GET_CTX();
    gl4a_es.glBeginTransformFeedback(primitiveMode);
    if (app_tf_query_active)
        return;
    struct tf_record *r = tf_record(current_tf(), true);
    if (!r->query)
        gl4a_es.glGenQueries(1, &r->query);
    r->prim_mode = primitiveMode;
    r->active = true;
    gl4a_query_invalidate(r->query);
    gl4a_es.glBeginQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, r->query);
}

void GL4A_APIENTRY glEndTransformFeedback(void)
{
    GET_CTX();
    struct tf_record *r = tf_record(current_tf(), false);
    if (r && r->active) {
        gl4a_es.glEndQuery(GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN);
        r->active = false;
    }
    gl4a_es.glEndTransformFeedback();
}

static void draw_tf(struct gl4a_context *ctx, GLenum mode, GLuint id, GLsizei instances)
{
    struct tf_record *r = tf_record(id, false);
    if (!r || !r->query) {
        GL4A_WARN_ONCE("glDrawTransformFeedback: no recorded primitive count");
        return;
    }
    GLuint prims = (GLuint)gl4a_query_result(r->query, GL_QUERY_RESULT);
    GLsizei per = r->prim_mode == GL_TRIANGLES ? 3 : r->prim_mode == GL_LINES ? 2 : 1;
    draw_arrays(ctx, mode, 0, (GLsizei)prims * per, instances, 0);
}

void GL4A_APIENTRY glDrawTransformFeedback(GLenum mode, GLuint id)
{
    GET_CTX();
    draw_tf(ctx, mode, id, 1);
}

void GL4A_APIENTRY glDrawTransformFeedbackInstanced(GLenum mode, GLuint id,
                                                    GLsizei instancecount)
{
    GET_CTX();
    draw_tf(ctx, mode, id, instancecount);
}

void GL4A_APIENTRY glDrawTransformFeedbackStream(GLenum mode, GLuint id, GLuint stream)
{
    GET_CTX();
    if (stream)
        GL4A_WARN_ONCE("transform feedback streams other than 0 are unsupported");
    draw_tf(ctx, mode, id, 1);
}

void GL4A_APIENTRY glDrawTransformFeedbackStreamInstanced(GLenum mode, GLuint id, GLuint stream,
                                                          GLsizei instancecount)
{
    GET_CTX();
    draw_tf(ctx, mode, id, instancecount);
}
