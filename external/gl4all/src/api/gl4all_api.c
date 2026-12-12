/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* GL4ALL native API (include/GL4ALL/gl4all.h). */
#include "gl4a_internal.h"

#include <GL4ALL/gl4all.h>

#define EXPORT __attribute__((visibility("default")))

EXPORT GL4ALLcontext *gl4allCreateContext(int major, int minor, int flags, GL4ALLcontext *share)
{
    int profile = (flags & GL4ALL_CONTEXT_COMPATIBILITY_BIT) ? GL_CONTEXT_COMPATIBILITY_PROFILE_BIT
                                                           : GL_CONTEXT_CORE_PROFILE_BIT;
    return (GL4ALLcontext *)gl4a_context_create(major, minor,
                                                flags & ~GL4ALL_CONTEXT_COMPATIBILITY_BIT,
                                                profile, (struct gl4a_context *)share);
}

EXPORT void gl4allDestroyContext(GL4ALLcontext *ctx)
{
    gl4a_context_destroy((struct gl4a_context *)ctx);
}

EXPORT GL4ALLsurface *gl4allCreateSurface(int width, int height, int samples, unsigned attribs)
{
    struct gl4a_surface *s = gl4a_surface_create(
        width, height, samples, attribs & GL4ALL_SURFACE_ALPHA, attribs & GL4ALL_SURFACE_DEPTH,
        attribs & GL4ALL_SURFACE_STENCIL, attribs & GL4ALL_SURFACE_DOUBLEBUFFER);
    s->srgb = attribs & GL4ALL_SURFACE_SRGB;
    return (GL4ALLsurface *)s;
}

EXPORT void gl4allResizeSurface(GL4ALLsurface *surface, int width, int height)
{
    gl4a_surface_resize((struct gl4a_surface *)surface, width, height);
    struct gl4a_context *ctx = gl4a_current;
    if (ctx && (ctx->draw_surface == (struct gl4a_surface *)surface ||
                ctx->read_surface == (struct gl4a_surface *)surface))
        gl4a_bind_default_fbos(ctx);
}

EXPORT void gl4allDestroySurface(GL4ALLsurface *surface)
{
    gl4a_surface_unref((struct gl4a_surface *)surface);
}

EXPORT int gl4allMakeCurrent(GL4ALLcontext *ctx, GL4ALLsurface *draw, GL4ALLsurface *read)
{
    return gl4a_make_current((struct gl4a_context *)ctx, (struct gl4a_surface *)draw,
                             (struct gl4a_surface *)(read ? read : draw));
}

EXPORT GL4ALLcontext *gl4allGetCurrentContext(void)
{
    return (GL4ALLcontext *)gl4a_current;
}

EXPORT int gl4allReadSurface(GL4ALLsurface *surface, void *rgba, int stride)
{
    struct gl4a_context *ctx = gl4a_current;
    if (!ctx)
        return 0;
    return gl4a_surface_read(ctx, (struct gl4a_surface *)surface, rgba, stride, false, true);
}

EXPORT int gl4allGetVersion(int *major, int *minor)
{
    if (!gl4a_driver_init())
        return 0;
    if (major)
        *major = gl4a_caps.gl_major;
    if (minor)
        *minor = gl4a_caps.gl_minor;
    return 1;
}
