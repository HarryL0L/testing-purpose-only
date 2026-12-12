/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* GL errors: GL4ALL-generated errors are queued ahead of driver errors. */
#include "gl4a_internal.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

void gl4a_no_context(const char *fn)
{
    GL4A_WARN_ONCE("%s called without a current context", fn);
}

static void report_debug(struct gl4a_context *ctx, GLenum err, const char *msg)
{
    if (ctx->debug_callback)
        ctx->debug_callback(GL_DEBUG_SOURCE_API, GL_DEBUG_TYPE_ERROR, err,
                            GL_DEBUG_SEVERITY_HIGH, (GLsizei)strlen(msg), msg,
                            ctx->debug_user);
}

void gl4a_set_error(struct gl4a_context *ctx, GLenum err, const char *fmt, ...)
{
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    GL4A_DEBUG("GL error %s: %s", gl4a_enum_str(err), msg);
    if (ctx->error == GL_NO_ERROR)
        ctx->error = err;
    report_debug(ctx, err, msg);
}

void gl4a_unimplemented(const char *fn)
{
    struct gl4a_context *ctx = gl4a_current;
    /* Warn once per function name. */
    static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    static struct gl4a_map seen;
    uint32_t h = 2166136261u;
    for (const char *p = fn; *p; p++)
        h = (h ^ (uint8_t)*p) * 16777619u;
    h |= 1;
    pthread_mutex_lock(&lock);
    bool first = !gl4a_map_get(&seen, h);
    if (first)
        gl4a_map_put(&seen, h, (void *)1);
    pthread_mutex_unlock(&lock);
    if (first)
        GL4A_WARN("%s is not implemented", fn);
    if (ctx)
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "%s is not implemented by GL4ALL", fn);
}

void gl4a_missing_es(const char *fn)
{
    struct gl4a_context *ctx = gl4a_current;
    GL4A_WARN_ONCE("driver lacks the ES entry point needed by %s", fn);
    if (ctx)
        gl4a_set_error(ctx, GL_INVALID_OPERATION, "%s is not supported by the ES driver", fn);
}

GLenum GL4A_APIENTRY glGetError(void)
{
    GET_CTX(GL_INVALID_OPERATION);
    GLenum e = ctx->error;
    if (e != GL_NO_ERROR) {
        ctx->error = GL_NO_ERROR;
        return e;
    }
    return gl4a_es.glGetError();
}

void gl4a_stash_es_error(struct gl4a_context *ctx)
{
    GLenum e = gl4a_es.glGetError();
    if (e != GL_NO_ERROR && ctx->error == GL_NO_ERROR)
        ctx->error = e;
}
