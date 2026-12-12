/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Queries: occlusion counting, timers, indexed queries, conditional rendering. */
#include "gl4a_internal.h"

#include <math.h>
#include <stdlib.h>

void gl4a_note_app_tf_query(bool active);

/* Conditional rendering is emulated on the CPU (ES has no equivalent). */
static __thread bool cond_active, cond_skip;

bool gl4a_conditional_skip(struct gl4a_context *ctx)
{
    return cond_active && cond_skip;
}

static GLenum es_query_target(GLenum target)
{
    switch (target) {
    case GL_SAMPLES_PASSED:
        /* ES only reports a boolean; most apps only test for > 0. */
        GL4A_WARN_ONCE("GL_SAMPLES_PASSED is approximated with GL_ANY_SAMPLES_PASSED");
        return GL_ANY_SAMPLES_PASSED;
    }
    return target;
}

void GL4A_APIENTRY glBeginQuery(GLenum target, GLuint id)
{
    GET_CTX();
    if (target == GL_TIME_ELAPSED && !gl4a_caps.timer_query) {
        gl4a_missing_es("glBeginQuery(GL_TIME_ELAPSED)");
        return;
    }
    if (target == GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN)
        gl4a_note_app_tf_query(true);
    gl4a_query_invalidate(id);
    gl4a_es.glBeginQuery(es_query_target(target), id);
}

void GL4A_APIENTRY glEndQuery(GLenum target)
{
    GET_CTX();
    if (target == GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN)
        gl4a_note_app_tf_query(false);
    gl4a_es.glEndQuery(es_query_target(target));
}

void GL4A_APIENTRY glBeginQueryIndexed(GLenum target, GLuint index, GLuint id)
{
    GET_CTX();
    if (index != 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glBeginQueryIndexed index %u", index);
        return;
    }
    glBeginQuery(target, id);
}

void GL4A_APIENTRY glEndQueryIndexed(GLenum target, GLuint index)
{
    glEndQuery(target);
}

void GL4A_APIENTRY glGetQueryiv(GLenum target, GLenum pname, GLint *params)
{
    GET_CTX();
    if (pname == GL_QUERY_COUNTER_BITS) {
        if ((target == GL_TIME_ELAPSED || target == GL_TIMESTAMP) && gl4a_es.glGetQueryivEXT) {
            gl4a_es.glGetQueryivEXT(target, pname, params);
            return;
        }
        *params = target == GL_TIME_ELAPSED || target == GL_TIMESTAMP ? 64 : 32;
        return;
    }
    if (target == GL_TIMESTAMP) {
        *params = 0;
        return;
    }
    gl4a_es.glGetQueryiv(es_query_target(target), pname, params);
}

void GL4A_APIENTRY glGetQueryIndexediv(GLenum target, GLuint index, GLenum pname, GLint *params)
{
    glGetQueryiv(target, pname, params);
}

void GL4A_APIENTRY glQueryCounter(GLuint id, GLenum target)
{
    GET_CTX();
    if (gl4a_es.glQueryCounterEXT) {
        gl4a_query_invalidate(id);
        gl4a_es.glQueryCounterEXT(id, target);
        return;
    }
    gl4a_missing_es("glQueryCounter");
}

/* Results are cached after the first successful read: some drivers (Mali r32)
 * return 0 when a query result is read a second time. */
struct cached_result {
    GLuint64 value;
};
static struct gl4a_map result_cache;
static pthread_mutex_t cache_lock = PTHREAD_MUTEX_INITIALIZER;

void gl4a_query_invalidate(GLuint id)
{
    pthread_mutex_lock(&cache_lock);
    free(gl4a_map_remove(&result_cache, id));
    pthread_mutex_unlock(&cache_lock);
}

static GLuint64 driver_result(GLuint id, GLenum pname)
{
    if (gl4a_es.glGetQueryObjectui64vEXT) {
        GLuint64 v = 0;
        gl4a_es.glGetQueryObjectui64vEXT(id, pname, &v);
        return v;
    }
    GLuint v = 0;
    gl4a_es.glGetQueryObjectuiv(id, pname, &v);
    return v;
}

GLuint64 gl4a_query_result(GLuint id, GLenum pname)
{
    pthread_mutex_lock(&cache_lock);
    struct cached_result *c = gl4a_map_get(&result_cache, id);
    GLuint64 cached = c ? c->value : 0;
    pthread_mutex_unlock(&cache_lock);
    if (c) {
        if (pname == GL_QUERY_RESULT_AVAILABLE)
            return 1;
        return cached;
    }
    if (pname == GL_QUERY_RESULT_NO_WAIT) {
        if (!driver_result(id, GL_QUERY_RESULT_AVAILABLE))
            return 0;
        pname = GL_QUERY_RESULT;
    }
    GLuint64 v = driver_result(id, pname);
    if (pname == GL_QUERY_RESULT) {
        c = malloc(sizeof(*c));
        c->value = v;
        pthread_mutex_lock(&cache_lock);
        free(gl4a_map_remove(&result_cache, id));
        gl4a_map_put(&result_cache, id, c);
        pthread_mutex_unlock(&cache_lock);
    }
    return v;
}

static GLuint64 query_result(GLuint id, GLenum pname)
{
    return gl4a_query_result(id, pname);
}

void GL4A_APIENTRY glDeleteQueries(GLsizei n, const GLuint *ids)
{
    GET_CTX();
    for (GLsizei i = 0; i < n; i++)
        gl4a_query_invalidate(ids[i]);
    gl4a_es.glDeleteQueries(n, ids);
}

/* With a query buffer bound, params is an offset into it (ARB_query_buffer_object);
 * GL_QUERY_RESULT_NO_WAIT leaves the buffer untouched while the result is pending. */
static bool to_query_buffer(struct gl4a_context *ctx, GLuint id, GLenum pname, void *params,
                            size_t size, bool sgn)
{
    if (!ctx->query_buffer)
        return false;
    if (pname == GL_QUERY_RESULT_NO_WAIT && !query_result(id, GL_QUERY_RESULT_AVAILABLE))
        return true;
    GLuint64 v = query_result(id, pname == GL_QUERY_RESULT_NO_WAIT ? GL_QUERY_RESULT : pname);
    union { GLint i; GLuint u; GLuint64 u64; } out;
    if (size == 8)
        out.u64 = sgn && v > 0x7fffffffffffffffull ? 0x7fffffffffffffffull : v;
    else if (sgn)
        out.i = v > 0x7fffffff ? 0x7fffffff : (GLint)v;
    else
        out.u = v > 0xffffffffu ? 0xffffffffu : (GLuint)v;
    glNamedBufferSubData(ctx->query_buffer, (GLintptr)params, (GLsizeiptr)size, &out);
    return true;
}

void GL4A_APIENTRY glGetQueryObjectiv(GLuint id, GLenum pname, GLint *params)
{
    GET_CTX();
    if (to_query_buffer(ctx, id, pname, params, 4, true))
        return;
    GLuint64 v = query_result(id, pname);
    *params = v > 0x7fffffff ? 0x7fffffff : (GLint)v;
}

void GL4A_APIENTRY glGetQueryObjectuiv(GLuint id, GLenum pname, GLuint *params)
{
    GET_CTX();
    if (to_query_buffer(ctx, id, pname, params, 4, false))
        return;
    GLuint64 v = query_result(id, pname);
    *params = v > 0xffffffffu ? 0xffffffffu : (GLuint)v;
}

void GL4A_APIENTRY glGetQueryObjecti64v(GLuint id, GLenum pname, GLint64 *params)
{
    GET_CTX();
    if (to_query_buffer(ctx, id, pname, params, 8, true))
        return;
    *params = (GLint64)query_result(id, pname);
}

void GL4A_APIENTRY glGetQueryObjectui64v(GLuint id, GLenum pname, GLuint64 *params)
{
    GET_CTX();
    if (to_query_buffer(ctx, id, pname, params, 8, false))
        return;
    *params = query_result(id, pname);
}

static bool query_active(GLuint id)
{
    static const GLenum targets[] = {
        GL_ANY_SAMPLES_PASSED, GL_ANY_SAMPLES_PASSED_CONSERVATIVE,
        GL_TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN, GL_PRIMITIVES_GENERATED, GL_TIME_ELAPSED,
    };
    for (size_t i = 0; i < sizeof(targets) / sizeof(targets[0]); i++) {
        if (targets[i] == GL_TIME_ELAPSED && !gl4a_caps.timer_query)
            continue;
        GLint cur = 0;
        gl4a_es.glGetQueryiv(targets[i], GL_CURRENT_QUERY, &cur);
        if ((GLuint)cur == id)
            return true;
    }
    return false;
}

static bool query_buffer_valid(struct gl4a_context *ctx, GLuint id, GLuint buffer, GLenum pname,
                               GLintptr offset, size_t size)
{
    if (pname != GL_QUERY_RESULT && pname != GL_QUERY_RESULT_AVAILABLE &&
        pname != GL_QUERY_RESULT_NO_WAIT) {
        gl4a_set_error(ctx, GL_INVALID_ENUM, "glGetQueryBufferObject: pname %s",
                       gl4a_enum_str(pname));
        return false;
    }
    if (offset < 0) {
        gl4a_set_error(ctx, GL_INVALID_VALUE, "glGetQueryBufferObject: negative offset");
        return false;
    }
    if (!gl4a_es.glIsQuery(id) || query_active(id)) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glGetQueryBufferObject: query %u", id);
        return false;
    }
    if (!gl4a_es.glIsBuffer(buffer)) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glGetQueryBufferObject: buffer %u", buffer);
        return false;
    }
    GLint64 buf_size = 0;
    glGetNamedBufferParameteri64v(buffer, GL_BUFFER_SIZE, &buf_size);
    if ((GLint64)offset + (GLint64)size > buf_size) {
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "glGetQueryBufferObject: offset past the buffer");
        return false;
    }
    return true;
}

/* glGetQueryBufferObject*: the GL 4.5 form that names the buffer. */
#define QUERY_BUFFER_OBJECT(fn, getter, T)                                                  \
    void GL4A_APIENTRY fn(GLuint id, GLuint buffer, GLenum pname, GLintptr offset)        \
    {                                                                                      \
        GET_CTX();                                                                         \
        if (!query_buffer_valid(ctx, id, buffer, pname, offset, sizeof(T)))                \
            return;                                                                        \
        GLuint saved = ctx->query_buffer;                                                  \
        ctx->query_buffer = buffer;                                                        \
        getter(id, pname, (T *)offset);                                                    \
        ctx->query_buffer = saved;                                                         \
    }
QUERY_BUFFER_OBJECT(glGetQueryBufferObjectiv, glGetQueryObjectiv, GLint)
QUERY_BUFFER_OBJECT(glGetQueryBufferObjectuiv, glGetQueryObjectuiv, GLuint)
QUERY_BUFFER_OBJECT(glGetQueryBufferObjecti64v, glGetQueryObjecti64v, GLint64)
QUERY_BUFFER_OBJECT(glGetQueryBufferObjectui64v, glGetQueryObjectui64v, GLuint64)

void GL4A_APIENTRY glBeginConditionalRender(GLuint id, GLenum mode)
{
    GET_CTX();
    cond_active = true;
    cond_skip = false;
    GLuint available = 1;
    bool wait = mode == GL_QUERY_WAIT || mode == GL_QUERY_BY_REGION_WAIT ||
                mode == GL_QUERY_WAIT_INVERTED || mode == GL_QUERY_BY_REGION_WAIT_INVERTED;
    if (!wait)
        available = (GLuint)query_result(id, GL_QUERY_RESULT_AVAILABLE);
    if (!available)
        return; /* NO_WAIT and not ready: render */
    GLuint64 result = query_result(id, GL_QUERY_RESULT);
    bool inverted = mode >= GL_QUERY_WAIT_INVERTED && mode <= GL_QUERY_BY_REGION_NO_WAIT_INVERTED;
    cond_skip = inverted ? result != 0 : result == 0;
    GL4A_DEBUG("conditional render: query %u result %llu -> %s", id, (unsigned long long)result, cond_skip ? "skip" : "draw");
}

void GL4A_APIENTRY glEndConditionalRender(void)
{
    GET_CTX();
    cond_active = false;
    cond_skip = false;
}

/* ------------------------------------------------------------ clears
 * Desktop GL does not sRGB-encode writes (clears included) while
 * GL_FRAMEBUFFER_SRGB is disabled. ES drivers with EXT_sRGB_write_control honor
 * that for draws but (at least Mali) still encode clears, so clears of sRGB
 * buffers are issued with the decoded color to store the requested value. */

static float srgb_decode(float c)
{
    c = c < 0 ? 0 : c > 1 ? 1 : c;
    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static bool needs_srgb_fixup(struct gl4a_context *ctx)
{
    return gl4a_caps.srgb_write_control && !ctx->framebuffer_srgb;
}

static bool draw_buffer_is_srgb(struct gl4a_context *ctx, GLint drawbuffer)
{
    GLint buf = GL_NONE;
    gl4a_es.glGetIntegerv(GL_DRAW_BUFFER0 + drawbuffer, &buf);
    if (buf == GL_NONE)
        return false;
    GLint type = GL_NONE, enc = GL_LINEAR;
    gl4a_es.glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, buf,
                                                  GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
    if (type == GL_NONE)
        return false;
    gl4a_es.glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, buf,
                                                  GL_FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING, &enc);
    return enc == GL_SRGB;
}

void GL4A_APIENTRY glClear(GLbitfield mask)
{
    GET_CTX();
    if (gl4a_conditional_skip(ctx))
        return;
    gl4a_viewport_restore(ctx);
    if ((mask & GL_COLOR_BUFFER_BIT) && needs_srgb_fixup(ctx)) {
        GLint n = 1;
        gl4a_es.glGetIntegerv(GL_MAX_DRAW_BUFFERS, &n);
        if (n > GL4A_MAX_DRAW_BUFFERS)
            n = GL4A_MAX_DRAW_BUFFERS;
        bool srgb[GL4A_MAX_DRAW_BUFFERS] = { false }, any = false;
        for (GLint i = 0; i < n; i++)
            any |= srgb[i] = draw_buffer_is_srgb(ctx, i);
        if (any) {
            GLfloat c[4], d[4];
            gl4a_es.glGetFloatv(GL_COLOR_CLEAR_VALUE, c);
            d[0] = srgb_decode(c[0]);
            d[1] = srgb_decode(c[1]);
            d[2] = srgb_decode(c[2]);
            d[3] = c[3];
            for (GLint i = 0; i < n; i++) {
                GLint buf = GL_NONE;
                gl4a_es.glGetIntegerv(GL_DRAW_BUFFER0 + i, &buf);
                if (buf != GL_NONE)
                    gl4a_es.glClearBufferfv(GL_COLOR, i, srgb[i] ? d : c);
            }
            mask &= ~(GLbitfield)GL_COLOR_BUFFER_BIT;
            if (!mask)
                return;
        }
    }
    gl4a_es.glClear(mask);
}

void GL4A_APIENTRY glClearBufferfv(GLenum buffer, GLint drawbuffer, const GLfloat *value)
{
    GET_CTX();
    if (gl4a_conditional_skip(ctx))
        return;
    gl4a_viewport_restore(ctx);
    if (buffer == GL_COLOR && needs_srgb_fixup(ctx) && draw_buffer_is_srgb(ctx, drawbuffer)) {
        GLfloat d[4] = { srgb_decode(value[0]), srgb_decode(value[1]), srgb_decode(value[2]),
                         value[3] };
        gl4a_es.glClearBufferfv(buffer, drawbuffer, d);
        return;
    }
    gl4a_es.glClearBufferfv(buffer, drawbuffer, value);
}
