/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Android window surfaces for the native API (gl4allCreateWindowSurface):
 * desktop GL rendered by GL4ALL inside an Android app, presented into an
 * ANativeWindow (SurfaceView, TextureView, NativeActivity, AImageReader, ...).
 *
 * The application renders into an ordinary GL4ALL surface (driver FBOs). At
 * gl4allSwapBuffers the context's ES context is bound to an ES window surface
 * created on the ANativeWindow, the frame is blitted into its back buffer and
 * the driver's eglSwapBuffers queues it; then the context's own surface binding
 * is restored. No X server, Wayland compositor or glvnd is involved. */
#include "gl4a_internal.h"

#include <GL4ALL/gl4all.h>

#include <EGL/egl.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>
#include <time.h>

#define EXPORT __attribute__((visibility("default")))

#ifdef __ANDROID__

struct anw_fns {
    void (*acquire)(void *);
    void (*release)(void *);
    int32_t (*width)(void *);
    int32_t (*height)(void *);
};

static const struct anw_fns *anw(void)
{
    static struct anw_fns f;
    static int state; /* 0 unknown, 1 ok, -1 unavailable */
    if (state == 0) {
        void *h = dlopen("libnativewindow.so", RTLD_NOW | RTLD_LOCAL);
        if (!h)
            h = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
        if (h) {
            f.acquire = (void (*)(void *))dlsym(h, "ANativeWindow_acquire");
            f.release = (void (*)(void *))dlsym(h, "ANativeWindow_release");
            f.width = (int32_t (*)(void *))dlsym(h, "ANativeWindow_getWidth");
            f.height = (int32_t (*)(void *))dlsym(h, "ANativeWindow_getHeight");
        }
        state = f.acquire && f.release && f.width && f.height ? 1 : -1;
        if (state < 0)
            GL4A_ERROR("ANativeWindow functions unavailable");
    }
    return state > 0 ? &f : NULL;
}

struct android_window {
    /* window/es_surf change under the lock (gl4allSetSurfaceWindow from the UI
     * thread) while the render thread presents under it */
    pthread_mutex_t lock;
    void *window;  /* ANativeWindow, referenced; NULL while detached */
    void *es_surf; /* driver EGL window surface on it */
    int interval, applied_interval;
    uint64_t next_ns; /* pacing while detached */
};

/* Current size of the window's buffers, from the EGL surface (which follows
 * resizes at the next frame) or the window itself. */
static void window_size(struct android_window *aw, int *w, int *h)
{
    if (!aw->window) {
        *w = *h = 0;
        return;
    }
    EGLint ew = 0, eh = 0;
    if (gl4a_egl.QuerySurface && gl4a_egl.QuerySurface(gl4a_drv.display, aw->es_surf, EGL_WIDTH, &ew) &&
        gl4a_egl.QuerySurface(gl4a_drv.display, aw->es_surf, EGL_HEIGHT, &eh) && ew > 0 && eh > 0) {
        *w = ew;
        *h = eh;
        return;
    }
    *w = anw()->width(aw->window);
    *h = anw()->height(aw->window);
}

static void present_locked(struct gl4a_surface *s, struct gl4a_context *ctx,
                           struct android_window *aw)
{
    void *dpy = gl4a_drv.display;
    void *own = ctx->es_surf ? ctx->es_surf : EGL_NO_SURFACE;
    if (!gl4a_egl.MakeCurrent(dpy, aw->es_surf, aw->es_surf, ctx->es_ctx)) {
        GL4A_ERROR("cannot bind the Android window surface (0x%x)", gl4a_egl.GetError());
        return;
    }
    if (aw->interval != aw->applied_interval && gl4a_egl.SwapInterval) {
        gl4a_egl.SwapInterval(dpy, aw->interval);
        aw->applied_interval = aw->interval;
    }
    gl4a_stash_es_error(ctx);
    GLint prev_read = 0, prev_draw = 0;
    gl4a_es.glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read);
    gl4a_es.glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_draw);
    GLboolean scissor = gl4a_es.glIsEnabled(GL_SCISSOR_TEST);
    GLboolean rast_discard = gl4a_es.glIsEnabled(GL_RASTERIZER_DISCARD);
    if (scissor)
        gl4a_es.glDisable(GL_SCISSOR_TEST);
    if (rast_discard)
        gl4a_es.glDisable(GL_RASTERIZER_DISCARD);

    int ww, wh;
    window_size(aw, &ww, &wh);
    gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, gl4a_surface_fbo(ctx, s));
    gl4a_es.glReadBuffer(GL_COLOR_ATTACHMENT0);
    gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    /* both are bottom-up GL images: no flip. A multisampled frame can only be
     * resolved 1:1; a single-sampled one is scaled if the window was resized
     * since the frame was rendered. */
    int dw = ww, dh = wh;
    if (s->samples) {
        dw = s->width < ww ? s->width : ww;
        dh = s->height < wh ? s->height : wh;
    }
    bool scale = !s->samples && (dw != s->width || dh != s->height);
    gl4a_es.glBlitFramebuffer(0, 0, s->samples ? dw : s->width, s->samples ? dh : s->height,
                              0, 0, dw, dh, GL_COLOR_BUFFER_BIT, scale ? GL_LINEAR : GL_NEAREST);
    if (!s->has_alpha) {
        /* the window buffer has alpha and the compositor blends with it: make an
         * alpha-less frame opaque */
        GLboolean mask[4];
        GLfloat clear[4];
        bool indexed = gl4a_es.glColorMaski && gl4a_es.glGetBooleani_v;
        if (indexed)
            gl4a_es.glGetBooleani_v(GL_COLOR_WRITEMASK, 0, mask);
        else
            gl4a_es.glGetBooleanv(GL_COLOR_WRITEMASK, mask);
        gl4a_es.glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
        if (indexed) /* the window has one draw buffer: keep other buffers' masks */
            gl4a_es.glColorMaski(0, GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
        else
            gl4a_es.glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_TRUE);
        gl4a_es.glClearColor(0, 0, 0, 1);
        gl4a_es.glClear(GL_COLOR_BUFFER_BIT);
        if (indexed)
            gl4a_es.glColorMaski(0, mask[0], mask[1], mask[2], mask[3]);
        else
            gl4a_es.glColorMask(mask[0], mask[1], mask[2], mask[3]);
        gl4a_es.glClearColor(clear[0], clear[1], clear[2], clear[3]);
    }
    if (!gl4a_egl.SwapBuffers(dpy, aw->es_surf))
        GL4A_ERROR("eglSwapBuffers on the Android window failed (0x%x)", gl4a_egl.GetError());

    gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, prev_read);
    gl4a_es.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, prev_draw);
    if (scissor)
        gl4a_es.glEnable(GL_SCISSOR_TEST);
    if (rast_discard)
        gl4a_es.glEnable(GL_RASTERIZER_DISCARD);
    gl4a_egl.MakeCurrent(dpy, own, own, ctx->es_ctx);
}

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}

/* Without a window there is no vsync to wait for: keep the frame rate the app
 * would get on screen (interval x GL4ALL_REFRESH_RATE, default 60 Hz) instead of
 * spinning while it is in the background. */
static void pace_detached(struct android_window *aw, int interval)
{
    if (interval <= 0)
        return;
    static int hz;
    if (!hz) {
        const char *v = gl4a_getenv("GL4ALL_REFRESH_RATE");
        hz = v && atoi(v) > 0 ? atoi(v) : 60;
    }
    uint64_t period = 1000000000ull * (unsigned)interval / (unsigned)hz;
    uint64_t now = now_ns();
    if (aw->next_ns > now && aw->next_ns - now <= period) {
        struct timespec ts = { (time_t)((aw->next_ns - now) / 1000000000u),
                               (long)((aw->next_ns - now) % 1000000000u) };
        nanosleep(&ts, NULL);
        aw->next_ns += period;
    } else {
        aw->next_ns = now + period;
    }
}

static void window_present(struct gl4a_surface *s, struct gl4a_context *ctx)
{
    struct android_window *aw = s->user;
    if (!aw || !s->storage_valid)
        return;
    pthread_mutex_lock(&aw->lock);
    bool attached = aw->es_surf != NULL;
    if (attached) /* detached: the frame is dropped */
        present_locked(s, ctx, aw);
    int interval = aw->interval;
    pthread_mutex_unlock(&aw->lock);
    if (!attached) /* outside the lock: the UI thread may attach meanwhile */
        pace_detached(aw, interval);
}

/* Binds the window (NULL: none) to aw; called with aw->lock held. */
static bool attach_locked(struct android_window *aw, void *window)
{
    if (aw->es_surf)
        gl4a_egl.DestroySurface(gl4a_drv.display, aw->es_surf);
    if (aw->window)
        anw()->release(aw->window);
    aw->es_surf = NULL;
    aw->window = NULL;
    if (!window)
        return true;
    void *es_surf = gl4a_egl.CreateWindowSurface(gl4a_drv.display, gl4a_drv.config, window, NULL);
    if (!es_surf) {
        GL4A_ERROR("eglCreateWindowSurface on the ANativeWindow failed (0x%x)", gl4a_egl.GetError());
        return false;
    }
    anw()->acquire(window);
    aw->window = window;
    aw->es_surf = es_surf;
    aw->applied_interval = -1; /* the swap interval belongs to the EGL surface */
    return true;
}

static void window_destroy_user(struct gl4a_surface *s)
{
    struct android_window *aw = s->user;
    if (!aw)
        return;
    attach_locked(aw, NULL);
    pthread_mutex_destroy(&aw->lock);
    free(aw);
    s->user = NULL;
}

EXPORT GL4ALLsurface *gl4allCreateWindowSurface(void *native_window, int samples, unsigned attribs)
{
    if (!native_window || !gl4a_driver_init() || !anw())
        return NULL;
    if (!gl4a_drv.window_config || !gl4a_egl.CreateWindowSurface || !gl4a_egl.SwapBuffers) {
        GL4A_ERROR("the driver has no window-capable EGLConfig");
        return NULL;
    }
    struct android_window *aw = calloc(1, sizeof(*aw));
    pthread_mutex_init(&aw->lock, NULL);
    if (!attach_locked(aw, native_window)) {
        pthread_mutex_destroy(&aw->lock);
        free(aw);
        return NULL;
    }
    aw->interval = gl4a_default_swap_interval();
    int w, h;
    window_size(aw, &w, &h);
    struct gl4a_surface *s = gl4a_surface_create(
        w > 0 ? w : 1, h > 0 ? h : 1, samples, attribs & GL4ALL_SURFACE_ALPHA,
        attribs & GL4ALL_SURFACE_DEPTH, attribs & GL4ALL_SURFACE_STENCIL, true);
    s->srgb = attribs & GL4ALL_SURFACE_SRGB;
    s->user = aw;
    s->present = window_present;
    s->destroy_user = window_destroy_user;
    GL4A_DEBUG("Android window surface %dx%d on ANativeWindow %p", w, h, native_window);
    return (GL4ALLsurface *)s;
}

EXPORT int gl4allSwapInterval(GL4ALLsurface *surface, int interval)
{
    struct gl4a_surface *s = (struct gl4a_surface *)surface;
    if (!s || s->present != window_present || interval < 0)
        return 0;
    ((struct android_window *)s->user)->interval = gl4a_app_swap_interval(interval);
    return 1;
}

EXPORT int gl4allSetSurfaceWindow(GL4ALLsurface *surface, void *native_window)
{
    struct gl4a_surface *s = (struct gl4a_surface *)surface;
    if (!s || s->present != window_present || (native_window && !anw()))
        return 0;
    struct android_window *aw = s->user;
    pthread_mutex_lock(&aw->lock);
    bool ok = attach_locked(aw, native_window);
    pthread_mutex_unlock(&aw->lock);
    GL4A_DEBUG("Android window surface %s ANativeWindow %p", native_window ? "attached to" : "detached",
               native_window);
    return ok;
}

/* Follows window resizes: the next frame renders at the window's new size. */
static void refresh_size(struct gl4a_surface *s, struct gl4a_context *ctx)
{
    struct android_window *aw = s->user;
    int w, h;
    pthread_mutex_lock(&aw->lock);
    window_size(aw, &w, &h);
    pthread_mutex_unlock(&aw->lock);
    if (w > 0 && h > 0 && (w != s->width || h != s->height)) {
        GL4A_DEBUG("Android window resized to %dx%d", w, h);
        gl4a_surface_resize(s, w, h);
        if (ctx->draw_surface == s || ctx->read_surface == s)
            gl4a_bind_default_fbos(ctx);
    }
}

EXPORT int gl4allSwapBuffers(GL4ALLsurface *surface)
{
    struct gl4a_surface *s = (struct gl4a_surface *)surface;
    struct gl4a_context *ctx = gl4a_current;
    if (!s || !ctx)
        return 0;
    if (s->present != window_present)
        return 1; /* offscreen surface: nothing to present */
    if (ctx->draw_surface != s && ctx->read_surface != s) {
        GL4A_DEBUG("gl4allSwapBuffers on a surface not current to this thread");
        return 0;
    }
    gl4a_es.glFlush();
    window_present(s, ctx);
    gl4a_surface_throttle(s);
    refresh_size(s, ctx);
    return 1;
}

#else /* !__ANDROID__ */

EXPORT GL4ALLsurface *gl4allCreateWindowSurface(void *native_window, int samples, unsigned attribs)
{
    return NULL;
}

EXPORT int gl4allSwapInterval(GL4ALLsurface *surface, int interval)
{
    return 0;
}

EXPORT int gl4allSetSurfaceWindow(GL4ALLsurface *surface, void *native_window)
{
    return 0;
}

EXPORT int gl4allSwapBuffers(GL4ALLsurface *surface)
{
    return surface && gl4a_current ? 1 : 0;
}

#endif
