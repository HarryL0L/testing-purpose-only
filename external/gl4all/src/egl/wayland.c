/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Wayland window surfaces.
 *
 * Frames reach the compositor as wl_shm buffers: Android has no GBM or DRM
 * render node, so compositors in Termux cannot import GPU buffers, and wl_shm
 * is the one buffer type they all accept.
 *
 * eglSwapBuffers copies the finished frame on the GPU into a texture (flipped
 * to top-down rows), inserts a fence and returns. A presenter thread (own ES
 * context in the shared group) waits for the fence and for the compositor's
 * frame callback (swap interval > 0), reads the texture as BGRA straight into
 * a free wl_shm buffer and commits it, so the application's next frame
 * overlaps the readback. (Reading into client memory is several times faster
 * than mapping a pixel pack buffer, which Mali maps uncached.) Without fences
 * or BGRA readback, the swap reads and commits synchronously instead.
 *
 * Each window's Wayland objects live on a private event queue, dispatched only
 * by the thread that presents to it; the application's own event dispatching
 * never sees them. */
#include "wayland.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wayland-egl-backend.h>

#define MAX_BUFS 4
#define RING 2
#define WAIT_TIMEOUT_MS 100 /* per wait; hidden windows get no frame callbacks */

struct gl4a_wl_display {
    struct wl_display *dpy;
    bool own;
    struct wl_event_queue *queue;
    struct wl_registry *registry;
    struct wl_shm *shm;
};

struct wl_buf {
    struct wl_buffer *buffer;
    void *data;
    size_t size;
    int w, h;
    bool busy; /* attached, not yet released by the compositor */
};

/* a frame copied into a texture, waiting for the presenter thread */
struct frame {
    GLuint tex;
    int tex_w, tex_h;
    void *sync; /* EGLSyncKHR */
    int w, h, interval;
    bool queued;
};

struct gl4a_wl_window {
    struct gl4a_wl_display *wd;
    struct wl_egl_window *win; /* NULL once the application destroyed it */
    struct wl_event_queue *queue;
    struct wl_surface *surface; /* wrappers of win->surface and the wl_shm, on queue */
    struct wl_shm *shm;
    struct wl_callback *frame_cb;
    struct wl_buf bufs[MAX_BUFS];
    int nbufs;
    bool alpha;
    /* presenter thread */
    bool threaded, thread_failed, quit;
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t cond;
    void *es_ctx, *es_surf;
    GLuint read_fbo; /* presenter context */
    struct frame frames[RING];
    int submit_idx, present_idx;
    struct gl4a_wl_window *next_live;
};

static void stop_thread(struct gl4a_wl_window *ww);

/* ------------------------------------------------------------ displays */

bool gl4a_wl_is_display(void *native)
{
    /* a wl_display starts with its wl_proxy, whose first member is the
     * interface pointer */
    return native && *(void **)native == &wl_display_interface;
}

static void registry_global(void *data, struct wl_registry *reg, uint32_t name,
                            const char *iface, uint32_t version)
{
    struct gl4a_wl_display *wd = data;
    if (strcmp(iface, wl_shm_interface.name) == 0 && !wd->shm)
        wd->shm = wl_registry_bind(reg, name, &wl_shm_interface, 1);
}

static void registry_remove(void *data, struct wl_registry *reg, uint32_t name)
{
}

static const struct wl_registry_listener registry_listener = { registry_global, registry_remove };

struct gl4a_wl_display *gl4a_wl_display_open(void *native)
{
    struct gl4a_wl_display *wd = calloc(1, sizeof(*wd));
    wd->dpy = native;
    if (!wd->dpy) {
        wd->dpy = wl_display_connect(NULL);
        wd->own = true;
        if (!wd->dpy) {
            GL4A_ERROR("EGL: cannot connect to the Wayland display");
            free(wd);
            return NULL;
        }
    }
    wd->queue = wl_display_create_queue(wd->dpy);
    struct wl_display *wrap = wl_proxy_create_wrapper(wd->dpy);
    wl_proxy_set_queue((struct wl_proxy *)wrap, wd->queue);
    wd->registry = wl_display_get_registry(wrap);
    wl_proxy_wrapper_destroy(wrap);
    wl_registry_add_listener(wd->registry, &registry_listener, wd);
    if (wl_display_roundtrip_queue(wd->dpy, wd->queue) < 0 || !wd->shm) {
        GL4A_ERROR("EGL: the Wayland compositor offers no wl_shm");
        gl4a_wl_display_close(wd);
        return NULL;
    }
    return wd;
}

void gl4a_wl_display_close(struct gl4a_wl_display *wd)
{
    if (!wd)
        return;
    if (wd->shm)
        wl_shm_destroy(wd->shm);
    if (wd->registry)
        wl_registry_destroy(wd->registry);
    if (wd->queue)
        wl_event_queue_destroy(wd->queue);
    if (wd->own)
        wl_display_disconnect(wd->dpy);
    free(wd);
}

/* Waits up to timeout_ms for events on the window's queue and dispatches them;
 * the prepare/read protocol keeps this safe next to the application's own
 * dispatching on other threads. Returns false on a broken connection. */
static bool dispatch_wait(struct gl4a_wl_window *ww, int timeout_ms)
{
    struct wl_display *dpy = ww->wd->dpy;
    while (wl_display_prepare_read_queue(dpy, ww->queue) != 0)
        if (wl_display_dispatch_queue_pending(dpy, ww->queue) < 0)
            return false;
    if (wl_display_flush(dpy) < 0 && errno != EAGAIN) {
        wl_display_cancel_read(dpy);
        return false;
    }
    struct pollfd pfd = { wl_display_get_fd(dpy), POLLIN, 0 };
    int r;
    do
        r = poll(&pfd, 1, timeout_ms);
    while (r < 0 && errno == EINTR);
    if (r > 0) {
        if (wl_display_read_events(dpy) < 0)
            return false;
    } else {
        wl_display_cancel_read(dpy);
    }
    return wl_display_dispatch_queue_pending(dpy, ww->queue) >= 0;
}

/* ------------------------------------------------------------ buffers */

static int create_shm_fd(size_t size)
{
    int fd = -1;
#ifdef __NR_memfd_create
    fd = (int)syscall(__NR_memfd_create, "gl4all-wayland", 1 /* MFD_CLOEXEC */);
#endif
    if (fd < 0) {
        const char *dir = getenv("XDG_RUNTIME_DIR");
        if (!dir)
            dir = getenv("TMPDIR");
        char path[512];
        snprintf(path, sizeof(path), "%s/gl4all-wl-XXXXXX", dir ? dir : "/tmp");
        fd = mkstemp(path);
        if (fd >= 0) {
            unlink(path);
            fcntl(fd, F_SETFD, FD_CLOEXEC);
        }
    }
    if (fd >= 0 && ftruncate(fd, (off_t)size) < 0) {
        close(fd);
        fd = -1;
    }
    return fd;
}

static void buffer_release(void *data, struct wl_buffer *buffer)
{
    ((struct wl_buf *)data)->busy = false;
}

static const struct wl_buffer_listener buffer_listener = { buffer_release };

static void buf_free(struct wl_buf *b)
{
    if (b->buffer)
        wl_buffer_destroy(b->buffer);
    if (b->data)
        munmap(b->data, b->size);
    memset(b, 0, sizeof(*b));
}

static bool buf_alloc(struct gl4a_wl_window *ww, struct wl_buf *b, int w, int h)
{
    buf_free(b);
    size_t size = (size_t)w * h * 4;
    int fd = create_shm_fd(size);
    if (fd < 0) {
        GL4A_ERROR("EGL: cannot create shared memory for a Wayland buffer");
        return false;
    }
    void *data = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) {
        close(fd);
        return false;
    }
    struct wl_shm_pool *pool = wl_shm_create_pool(ww->shm, fd, (int32_t)size);
    b->buffer = wl_shm_pool_create_buffer(pool, 0, w, h, w * 4,
                                          ww->alpha ? WL_SHM_FORMAT_ARGB8888 : WL_SHM_FORMAT_XRGB8888);
    wl_shm_pool_destroy(pool);
    close(fd);
    wl_buffer_add_listener(b->buffer, &buffer_listener, b);
    b->data = data;
    b->size = size;
    b->w = w;
    b->h = h;
    return true;
}

/* A buffer the compositor no longer reads, sized w x h. Uses up to three
 * buffers, then waits for a release; adds a fourth when that takes too long. */
static struct wl_buf *get_buffer(struct gl4a_wl_window *ww, int w, int h)
{
    for (int attempt = 0;; attempt++) {
        /* read release events already on the socket, without blocking */
        if (!dispatch_wait(ww, 0))
            return NULL;
        for (int i = 0; i < ww->nbufs; i++) {
            struct wl_buf *b = &ww->bufs[i];
            if (b->busy)
                continue;
            if ((b->w == w && b->h == h) || buf_alloc(ww, b, w, h))
                return b;
            return NULL;
        }
        if (ww->nbufs < 3 || (attempt > 0 && ww->nbufs < MAX_BUFS)) {
            struct wl_buf *b = &ww->bufs[ww->nbufs];
            if (!buf_alloc(ww, b, w, h))
                return NULL;
            ww->nbufs++;
            return b;
        }
        if (attempt >= 10 || !dispatch_wait(ww, WAIT_TIMEOUT_MS)) {
            GL4A_WARN_ONCE("EGL: the Wayland compositor does not release buffers");
            return NULL;
        }
    }
}

/* ------------------------------------------------------------ profiling */

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec * 1e-6;
}

/* GL4ALL_PROFILE=1: per presented frame, average time waiting for the GPU,
 * the frame callback and a free buffer, and copying + committing; every 120 */
static void profile(double gpu_ms, double vsync_ms, double buf_ms, double copy_ms)
{
    static int enabled = -1, frames;
    static double t[4];
    if (enabled < 0)
        enabled = gl4a_env_bool("GL4ALL_PROFILE", false);
    if (!enabled)
        return;
    t[0] += gpu_ms;
    t[1] += vsync_ms;
    t[2] += buf_ms;
    t[3] += copy_ms;
    if (++frames == 120) {
        GL4A_INFO("present (wayland): GPU %.2f ms, frame callback %.2f ms, buffer %.2f ms, "
                  "copy+commit %.2f ms (avg over %d frames)",
                  t[0] / frames, t[1] / frames, t[2] / frames, t[3] / frames, frames);
        frames = 0;
        memset(t, 0, sizeof(t));
    }
}

/* ------------------------------------------------------------ committing */

static void frame_done(void *data, struct wl_callback *cb, uint32_t time)
{
    struct gl4a_wl_window *ww = data;
    wl_callback_destroy(cb);
    if (ww->frame_cb == cb)
        ww->frame_cb = NULL;
}

static const struct wl_callback_listener frame_listener = { frame_done };

/* vsync: waits until the compositor wants the next frame; never blocks for
 * long, as hidden windows get no frame callbacks */
static bool wait_frame_callback(struct gl4a_wl_window *ww)
{
    for (int i = 0; ww->frame_cb && i < 10; i++)
        if (!dispatch_wait(ww, WAIT_TIMEOUT_MS))
            return false;
    if (ww->frame_cb) {
        wl_callback_destroy(ww->frame_cb);
        ww->frame_cb = NULL;
    }
    return true;
}

/* attaches b (filled with a w x h frame) and commits it; called with ww->lock
 * held when threaded, as the application may destroy the native window */
static void commit(struct gl4a_wl_window *ww, struct wl_buf *b, int w, int h, int interval)
{
    struct wl_egl_window *win = ww->win;
    if (!win)
        return;
    if (wl_proxy_get_version((struct wl_proxy *)ww->surface) >= WL_SURFACE_OFFSET_SINCE_VERSION) {
        wl_surface_attach(ww->surface, b->buffer, 0, 0);
        if (win->dx || win->dy)
            wl_surface_offset(ww->surface, win->dx, win->dy);
    } else {
        wl_surface_attach(ww->surface, b->buffer, win->dx, win->dy);
    }
    win->dx = win->dy = 0;
    win->attached_width = w;
    win->attached_height = h;
    if (wl_proxy_get_version((struct wl_proxy *)ww->surface) >= WL_SURFACE_DAMAGE_BUFFER_SINCE_VERSION)
        wl_surface_damage_buffer(ww->surface, 0, 0, w, h);
    else
        wl_surface_damage(ww->surface, 0, 0, w, h);
    if (interval > 0) {
        ww->frame_cb = wl_surface_frame(ww->surface);
        wl_callback_add_listener(ww->frame_cb, &frame_listener, ww);
    }
    b->busy = true;
    wl_surface_commit(ww->surface);
    wl_display_flush(ww->wd->dpy);
}

/* ------------------------------------------------------------ presenter thread */

static pthread_mutex_t live_lock = PTHREAD_MUTEX_INITIALIZER;
static struct gl4a_wl_window *live;

/* presenter threads use the driver: stop them before its destructors run */
static void stop_all_at_exit(void)
{
    pthread_mutex_lock(&live_lock);
    for (struct gl4a_wl_window *ww = live; ww; ww = ww->next_live)
        stop_thread(ww);
    live = NULL;
    pthread_mutex_unlock(&live_lock);
}

static void *presenter_main(void *arg)
{
    struct gl4a_wl_window *ww = arg;
    void *surf = ww->es_surf ? ww->es_surf : EGL_NO_SURFACE;
    bool dead = !gl4a_egl.MakeCurrent(gl4a_drv.display, surf, surf, ww->es_ctx);
    if (dead)
        GL4A_ERROR("EGL: the Wayland presenter cannot make its ES context current");
    pthread_mutex_lock(&ww->lock);
    for (;;) {
        struct frame *f = &ww->frames[ww->present_idx];
        while (!ww->quit && !f->queued)
            pthread_cond_wait(&ww->cond, &ww->lock);
        if (ww->quit && !f->queued)
            break;
        pthread_mutex_unlock(&ww->lock);

        double t0 = now_ms();
        gl4a_egl.ClientWaitSyncKHR(gl4a_drv.display, f->sync, 0, EGL_FOREVER_KHR);
        gl4a_egl.DestroySyncKHR(gl4a_drv.display, f->sync);
        f->sync = NULL;
        double t1 = now_ms(), t2 = t1, t3 = t1;
        if (!dead && f->interval > 0)
            dead = !wait_frame_callback(ww);
        t2 = now_ms();
        struct wl_buf *b = dead ? NULL : get_buffer(ww, f->w, f->h);
        t3 = now_ms();
        if (b) {
            if (!ww->read_fbo)
                gl4a_es.glGenFramebuffers(1, &ww->read_fbo);
            gl4a_es.glBindFramebuffer(GL_READ_FRAMEBUFFER, ww->read_fbo);
            gl4a_es.glFramebufferTexture2D(GL_READ_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                                           GL_TEXTURE_2D, f->tex, 0);
            /* XRGB8888 / ARGB8888 are B, G, R, A in memory */
            gl4a_es.glReadPixels(0, 0, f->w, f->h, GL4A_ES_BGRA, GL_UNSIGNED_BYTE, b->data);
            if (gl4a_es.glGetError() == GL_NO_ERROR) {
                pthread_mutex_lock(&ww->lock);
                commit(ww, b, f->w, f->h, f->interval);
                pthread_mutex_unlock(&ww->lock);
            }
            profile(t1 - t0, t2 - t1, t3 - t2, now_ms() - t3);
        }

        pthread_mutex_lock(&ww->lock);
        f->queued = false;
        ww->present_idx = (ww->present_idx + 1) % RING;
        pthread_cond_broadcast(&ww->cond);
    }
    pthread_mutex_unlock(&ww->lock);
    if (ww->read_fbo)
        gl4a_es.glDeleteFramebuffers(1, &ww->read_fbo);
    ww->read_fbo = 0;
    for (int i = 0; i < RING; i++) {
        if (ww->frames[i].tex)
            gl4a_es.glDeleteTextures(1, &ww->frames[i].tex);
        ww->frames[i].tex = 0;
    }
    gl4a_egl.MakeCurrent(gl4a_drv.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    return NULL;
}

static bool start_thread(struct gl4a_wl_window *ww)
{
    if (!gl4a_egl.CreateSyncKHR || !gl4a_egl.ClientWaitSyncKHR || !gl4a_caps.read_format_bgra ||
        !gl4a_env_bool("GL4ALL_ASYNC_PRESENT", true))
        return false;
    /* ES context in the shared group for mapping the pack buffers */
    EGLint attrs[] = { EGL_CONTEXT_MAJOR_VERSION_KHR, gl4a_drv.es_major,
                       EGL_CONTEXT_MINOR_VERSION_KHR, gl4a_drv.es_minor, EGL_NONE };
    ww->es_ctx = gl4a_egl.CreateContext(gl4a_drv.display, gl4a_drv.config, gl4a_drv.root_ctx, attrs);
    if (ww->es_ctx == EGL_NO_CONTEXT)
        return false;
    if (!gl4a_caps.surfaceless) {
        static const EGLint pb[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
        ww->es_surf = gl4a_egl.CreatePbufferSurface(gl4a_drv.display, gl4a_drv.config, pb);
    }
    if (pthread_create(&ww->thread, NULL, presenter_main, ww) != 0) {
        gl4a_egl.DestroyContext(gl4a_drv.display, ww->es_ctx);
        ww->es_ctx = NULL;
        return false;
    }
    pthread_mutex_lock(&live_lock);
    static bool registered;
    if (!registered) {
        atexit(stop_all_at_exit);
        registered = true;
    }
    ww->next_live = live;
    live = ww;
    pthread_mutex_unlock(&live_lock);
    return true;
}

/* finishes the queued frames and ends the thread (idempotent) */
static void stop_thread(struct gl4a_wl_window *ww)
{
    if (!ww->threaded)
        return;
    pthread_mutex_lock(&ww->lock);
    ww->quit = true;
    pthread_cond_broadcast(&ww->cond);
    pthread_mutex_unlock(&ww->lock);
    pthread_join(ww->thread, NULL);
    ww->threaded = false;
    if (ww->es_surf)
        gl4a_egl.DestroySurface(gl4a_drv.display, ww->es_surf);
    gl4a_egl.DestroyContext(gl4a_drv.display, ww->es_ctx);
    ww->es_surf = ww->es_ctx = NULL;
}

/* ------------------------------------------------------------ windows */

static void window_resized(struct wl_egl_window *win, void *data)
{
    /* picked up at the next swap or eglQuerySurface */
}

static void window_destroyed(void *data)
{
    struct gl4a_wl_window *ww = data;
    pthread_mutex_lock(&ww->lock);
    /* the application destroys the wl_surface next: let queued frames finish */
    for (int i = 0; i < RING; i++)
        while (ww->threaded && ww->frames[i].queued && !ww->quit)
            pthread_cond_wait(&ww->cond, &ww->lock);
    ww->win = NULL;
    pthread_mutex_unlock(&ww->lock);
}

struct gl4a_wl_window *gl4a_wl_window_create(struct gl4a_wl_display *wd, void *native, bool alpha)
{
    struct wl_egl_window *win = native;
    if (!wd || !win || !win->surface || win->driver_private) {
        GL4A_ERROR("EGL: invalid or already used wl_egl_window");
        return NULL;
    }
    struct gl4a_wl_window *ww = calloc(1, sizeof(*ww));
    ww->wd = wd;
    ww->win = win;
    ww->alpha = alpha;
    ww->queue = wl_display_create_queue(wd->dpy);
    ww->surface = wl_proxy_create_wrapper(win->surface);
    wl_proxy_set_queue((struct wl_proxy *)ww->surface, ww->queue);
    ww->shm = wl_proxy_create_wrapper(wd->shm);
    wl_proxy_set_queue((struct wl_proxy *)ww->shm, ww->queue);
    pthread_mutex_init(&ww->lock, NULL);
    pthread_cond_init(&ww->cond, NULL);
    win->driver_private = ww;
    win->resize_callback = window_resized;
    win->destroy_window_callback = window_destroyed;
    return ww;
}

void gl4a_wl_window_destroy(struct gl4a_wl_window *ww)
{
    if (!ww)
        return;
    pthread_mutex_lock(&live_lock);
    for (struct gl4a_wl_window **it = &live; *it; it = &(*it)->next_live)
        if (*it == ww) {
            *it = ww->next_live;
            break;
        }
    pthread_mutex_unlock(&live_lock);
    stop_thread(ww);
    if (ww->frame_cb)
        wl_callback_destroy(ww->frame_cb);
    for (int i = 0; i < ww->nbufs; i++)
        buf_free(&ww->bufs[i]);
    for (int i = 0; i < RING; i++) {
        if (ww->frames[i].sync)
            gl4a_egl.DestroySyncKHR(gl4a_drv.display, ww->frames[i].sync);
        if (ww->frames[i].tex && gl4a_current)
            gl4a_es.glDeleteTextures(1, &ww->frames[i].tex);
    }
    if (ww->win) {
        ww->win->driver_private = NULL;
        ww->win->resize_callback = NULL;
        ww->win->destroy_window_callback = NULL;
    }
    wl_proxy_wrapper_destroy(ww->shm);
    wl_proxy_wrapper_destroy(ww->surface);
    wl_display_flush(ww->wd->dpy);
    wl_event_queue_destroy(ww->queue);
    pthread_cond_destroy(&ww->cond);
    pthread_mutex_destroy(&ww->lock);
    free(ww);
}

bool gl4a_wl_window_size(struct gl4a_wl_window *ww, int *w, int *h)
{
    if (!ww || !ww->win)
        return false;
    *w = ww->win->width > 0 ? ww->win->width : 1;
    *h = ww->win->height > 0 ? ww->win->height : 1;
    return true;
}

/* without the presenter thread: read back and commit right away */
static bool present_sync(struct gl4a_wl_window *ww, struct gl4a_context *ctx,
                         struct gl4a_surface *s, int interval)
{
    double t0 = now_ms();
    if (interval > 0 && !wait_frame_callback(ww))
        return false;
    double t1 = now_ms();
    int w = s->width, h = s->height;
    struct wl_buf *b = get_buffer(ww, w, h);
    if (!b)
        return false;
    double t2 = now_ms();
    /* XRGB8888 / ARGB8888 are B, G, R, A in memory */
    if (!gl4a_surface_read(ctx, s, b->data, w * 4, true, true))
        return false;
    commit(ww, b, w, h, interval);
    profile(0, t1 - t0, t2 - t1, now_ms() - t2);
    return true;
}

bool gl4a_wl_window_present(struct gl4a_wl_window *ww, struct gl4a_context *ctx,
                            struct gl4a_surface *s, int interval)
{
    if (!ww->win)
        return false;
    if (!ww->threaded && !ww->thread_failed) {
        ww->threaded = start_thread(ww);
        ww->thread_failed = !ww->threaded;
    }
    if (!ww->threaded)
        return present_sync(ww, ctx, s, interval);

    pthread_mutex_lock(&ww->lock);
    struct frame *f = &ww->frames[ww->submit_idx];
    if (f->queued && interval <= 0) {
        /* mailbox (swap interval 0): the presenter is behind, drop this frame */
        pthread_mutex_unlock(&ww->lock);
        return true;
    }
    while (f->queued) /* back-pressure: at most RING frames in flight */
        pthread_cond_wait(&ww->cond, &ww->lock);
    pthread_mutex_unlock(&ww->lock);

    if (!f->tex || f->tex_w != s->width || f->tex_h != s->height) {
        GLint prev = 0;
        gl4a_es.glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev);
        if (f->tex)
            gl4a_es.glDeleteTextures(1, &f->tex);
        gl4a_es.glGenTextures(1, &f->tex);
        gl4a_es.glBindTexture(GL_TEXTURE_2D, f->tex);
        gl4a_es.glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, s->width, s->height);
        gl4a_es.glBindTexture(GL_TEXTURE_2D, prev);
        f->tex_w = s->width;
        f->tex_h = s->height;
    }
    if (!gl4a_surface_blit_to_texture(ctx, s, f->tex))
        return false;
    f->w = s->width;
    f->h = s->height;
    f->interval = interval;
    f->sync = gl4a_egl.CreateSyncKHR(gl4a_drv.display, EGL_SYNC_FENCE_KHR, NULL);
    gl4a_es.glFlush();
    if (!f->sync)
        return false;
    pthread_mutex_lock(&ww->lock);
    f->queued = true;
    ww->submit_idx = (ww->submit_idx + 1) % RING;
    pthread_cond_broadcast(&ww->cond);
    pthread_mutex_unlock(&ww->lock);
    return true;
}
