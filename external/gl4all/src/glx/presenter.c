/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Asynchronous presentation.
 *
 * Zero-copy path (X servers whose DRI3 accepts Android hardware buffers, i.e.
 * termux-x11): the GL thread blits each finished frame into one of a few
 * AHardwareBuffers (EGLImage-backed textures, shared with the X server as DRI3
 * pixmaps), inserts an EGL fence and returns; the presenter thread waits for the
 * fence and presents the pixmap (Present extension). Buffers are reused once
 * the server reports them idle.
 *
 * Copy path (other servers): the GL thread reads each finished frame into a
 * pixel pack buffer, inserts an EGL fence and returns. A presenter thread (own
 * XCB connection, own ES context in the shared group) waits for the fence, maps
 * the buffer and pushes the frame to the window with MIT-SHM. Frames are shown
 * as soon as the GPU has produced them, and the application's CPU work overlaps
 * the GPU and the copy. */
#include "presenter.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <time.h>

#include <android/hardware_buffer.h>
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/socket.h>
#include <unistd.h>
#include <xcb/dri3.h>
#include <xcb/present.h>
#include <xcb/shm.h>
#include <xcb/xcb.h>

#define RING 2
#define DRI3_BUFS 3

/* not in the public NDK header; supported by the gralloc of every device
 * termux-x11 runs on (the server accepts it) */
#define GL4A_AHB_FORMAT_B8G8R8A8_UNORM 5

#ifndef EGL_NATIVE_BUFFER_ANDROID
#define EGL_NATIVE_BUFFER_ANDROID 0x3140
#endif

struct frame {
    GLuint pbo;
    size_t size;
    void *sync; /* EGLSyncKHR */
    int w, h;
    int buf; /* DRI3 buffer index */
    bool queued;
};

/* an AHardwareBuffer shared with the X server as a DRI3 pixmap */
struct dri3_buf {
    AHardwareBuffer *ahb;
    void *image; /* EGLImageKHR */
    GLuint tex;
    xcb_pixmap_t pixmap;
    int w, h;
    bool in_use; /* rendered into and not yet released by the server */
};

struct gl4a_presenter {
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t cond;
    bool quit, dead;
    xcb_connection_t *conn;
    xcb_drawable_t target;
    xcb_gcontext_t gc;
    uint8_t depth;
    void *es_ctx, *es_surf;
    struct frame frames[RING];
    int submit_idx, present_idx;
    /* double-buffered shared-memory images on the presenter connection */
    struct shm_slot {
        xcb_shm_seg_t seg;
        uint8_t *ptr;
        size_t size;
        bool busy; /* PutImage issued, completion event pending */
    } slots[2];
    int next_slot;
    uint8_t completion_event;
    bool use_shm;
    struct gl4a_presenter *next_live; /* list of live presenters (atexit) */
    /* DRI3 zero-copy presentation */
    bool dri3;
    struct dri3_buf bufs[DRI3_BUFS];
    xcb_special_event_t *present_events;
    uint32_t present_eid, serial;
    uint32_t completed; /* serial of the last frame the server reported complete */
    /* GL4ALL_PROFILE=1 statistics */
    bool profile;
    unsigned st_swaps, st_dropped, st_presented;
    double st_wait_ms, st_put_ms, st_start;
};

static double now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

/* Logs the frame rates every two seconds (called with p->lock held). */
static void profile_tick(struct gl4a_presenter *p)
{
    double t = now_ms();
    if (!p->st_start)
        p->st_start = t;
    double el = t - p->st_start;
    if (el < 2000.0)
        return;
    GL4A_INFO("present: %.1f swaps/s, %.1f shown/s, %.1f dropped/s; per shown frame: "
              "%.2f ms GPU wait, %.2f ms copy+PutImage",
              p->st_swaps * 1e3 / el, p->st_presented * 1e3 / el, p->st_dropped * 1e3 / el,
              p->st_presented ? p->st_wait_ms / p->st_presented : 0.0,
              p->st_presented ? p->st_put_ms / p->st_presented : 0.0);
    p->st_swaps = p->st_dropped = p->st_presented = 0;
    p->st_wait_ms = p->st_put_ms = 0;
    p->st_start = t;
}

static pthread_mutex_t live_lock = PTHREAD_MUTEX_INITIALIZER;
static struct gl4a_presenter *live;
static void stop_thread(struct gl4a_presenter *p);

/* Presenter threads use the driver; stop them before its destructors run. */
static void stop_all_at_exit(void)
{
    pthread_mutex_lock(&live_lock);
    for (struct gl4a_presenter *p = live; p; p = p->next_live)
        stop_thread(p);
    live = NULL;
    pthread_mutex_unlock(&live_lock);
}

/* ------------------------------------------------------------ shm (libandroid-shmem) */

static struct {
    int (*get)(key_t, size_t, int);
    void *(*at)(int, const void *, int);
    int (*dt)(const void *);
    int (*ctl)(int, int, struct shmid_ds *);
    int state;
} shm;

static bool shm_available(void)
{
    if (shm.state)
        return shm.state > 0;
    shm.state = -1;
    void *h = dlopen("libandroid-shmem.so", RTLD_NOW | RTLD_LOCAL);
    if (!h)
        return false;
    shm.get = dlsym(h, "shmget");
    shm.at = dlsym(h, "shmat");
    shm.dt = dlsym(h, "shmdt");
    shm.ctl = dlsym(h, "shmctl");
    if (shm.get && shm.at && shm.dt && shm.ctl)
        shm.state = 1;
    return shm.state > 0;
}

static void release_shm(struct gl4a_presenter *p)
{
    for (int i = 0; i < 2; i++) {
        struct shm_slot *sl = &p->slots[i];
        if (!sl->ptr)
            continue;
        xcb_shm_detach(p->conn, sl->seg);
        shm.dt(sl->ptr);
        sl->ptr = NULL;
        sl->size = 0;
        sl->busy = false;
    }
    xcb_flush(p->conn);
}

static bool ensure_slot(struct gl4a_presenter *p, struct shm_slot *sl, size_t size)
{
    if (sl->ptr && sl->size >= size)
        return true;
    if (sl->ptr) {
        xcb_shm_detach(p->conn, sl->seg);
        shm.dt(sl->ptr);
        sl->ptr = NULL;
    }
    if (!p->use_shm)
        return false;
    int id = shm.get(IPC_PRIVATE, size, IPC_CREAT | 0600);
    if (id < 0)
        return false;
    sl->ptr = shm.at(id, NULL, 0);
    if (sl->ptr == (void *)-1) {
        sl->ptr = NULL;
        return false;
    }
    sl->seg = xcb_generate_id(p->conn);
    xcb_generic_error_t *err =
        xcb_request_check(p->conn, xcb_shm_attach_checked(p->conn, sl->seg, id, 0));
    shm.ctl(id, IPC_RMID, NULL);
    if (err) {
        free(err);
        shm.dt(sl->ptr);
        sl->ptr = NULL;
        p->use_shm = false;
        return false;
    }
    sl->size = size;
    sl->busy = false;
    return true;
}

/* Handles one event: shm completions free their slot; errors on the target
 * drawable mean the window is gone. */
static void handle_event(struct gl4a_presenter *p, xcb_generic_event_t *ev)
{
    uint8_t type = ev->response_type & 0x7f;
    if (type == 0) {
        xcb_generic_error_t *e = (xcb_generic_error_t *)ev;
        if (e->error_code == XCB_DRAWABLE || e->error_code == XCB_WINDOW ||
            e->error_code == XCB_G_CONTEXT) {
            GL4A_DEBUG("presenter: target 0x%x is gone", p->target);
            p->dead = true;
        }
    } else if (p->completion_event && type == p->completion_event) {
        xcb_shm_completion_event_t *c = (xcb_shm_completion_event_t *)ev;
        for (int i = 0; i < 2; i++)
            if (p->slots[i].seg == c->shmseg)
                p->slots[i].busy = false;
    }
    free(ev);
}

/* ------------------------------------------------------------ DRI3 (zero copy) */

static struct {
    int (*allocate)(const AHardwareBuffer_Desc *, AHardwareBuffer **);
    void (*release)(AHardwareBuffer *);
    int (*send)(const AHardwareBuffer *, int);
    void *(*client_buffer)(const AHardwareBuffer *); /* eglGetNativeClientBufferANDROID */
    int state;
} ahb;

static bool ahb_available(void)
{
    if (ahb.state)
        return ahb.state > 0;
    ahb.state = -1;
    void *h = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
    if (!h)
        return false;
    ahb.allocate = dlsym(h, "AHardwareBuffer_allocate");
    ahb.release = dlsym(h, "AHardwareBuffer_release");
    ahb.send = dlsym(h, "AHardwareBuffer_sendHandleToUnixSocket");
    ahb.client_buffer = gl4a_egl.GetProcAddress("eglGetNativeClientBufferANDROID");
    if (ahb.allocate && ahb.release && ahb.send && ahb.client_buffer && gl4a_egl.CreateImageKHR &&
        gl4a_egl.DestroyImageKHR && gl4a_es.glEGLImageTargetTexture2DOES)
        ahb.state = 1;
    return ahb.state > 0;
}

/* termux-x11's DRI3 modifier: the fd is a socket over which the client sends
 * an AHardwareBuffer once the server asks for it. The buffer holds rows top
 * down (gl4a_surface_blit_to_texture flips the frame); the server records but
 * does not honor the "flipped" variant (1256). */
#define AHB_SOCKET_FD 1255

static void dri3_free_buf(struct gl4a_presenter *p, struct dri3_buf *b)
{
    if (b->pixmap)
        xcb_free_pixmap(p->conn, b->pixmap);
    if (b->tex)
        gl4a_es.glDeleteTextures(1, &b->tex);
    if (b->image)
        gl4a_egl.DestroyImageKHR(gl4a_drv.display, b->image);
    if (b->ahb)
        ahb.release(b->ahb);
    memset(b, 0, sizeof(*b));
}

/* Allocates the buffer, its GL texture and its X pixmap (GL thread). */
static bool dri3_alloc_buf(struct gl4a_presenter *p, struct dri3_buf *b, int w, int h)
{
    dri3_free_buf(p, b);
    AHardwareBuffer_Desc desc = { 0 };
    desc.width = w;
    desc.height = h;
    desc.layers = 1;
    /* X pixels are BGRA in memory, and termux-x11 shows imported buffers as
     * such; the blit into the buffer converts from the frame's RGBA */
    desc.format = GL4A_AHB_FORMAT_B8G8R8A8_UNORM;
    /* CPU-readable: the server must be able to serve GetImage (screenshots)
     * from it, which a GPU-only (compressed, tiled) buffer does not allow */
    desc.usage = AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                 AHARDWAREBUFFER_USAGE_CPU_READ_RARELY;
    if (ahb.allocate(&desc, &b->ahb) != 0) {
        b->ahb = NULL;
        return false;
    }
    static const EGLint img_attrs[] = { EGL_IMAGE_PRESERVED_KHR, EGL_TRUE, EGL_NONE };
    b->image = gl4a_egl.CreateImageKHR(gl4a_drv.display, EGL_NO_CONTEXT, EGL_NATIVE_BUFFER_ANDROID,
                                       ahb.client_buffer(b->ahb), img_attrs);
    if (!b->image) {
        dri3_free_buf(p, b);
        return false;
    }
    GLint prev = 0;
    gl4a_es.glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev);
    gl4a_es.glGenTextures(1, &b->tex);
    gl4a_es.glBindTexture(GL_TEXTURE_2D, b->tex);
    gl4a_es.glEGLImageTargetTexture2DOES(GL_TEXTURE_2D, b->image);
    gl4a_es.glBindTexture(GL_TEXTURE_2D, prev);

    int sv[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0) {
        dri3_free_buf(p, b);
        return false;
    }
    b->pixmap = xcb_generate_id(p->conn);
    xcb_void_cookie_t ck = xcb_dri3_pixmap_from_buffers_checked(
        p->conn, b->pixmap, p->target, 1, w, h, w * 4, 0, 0, 0, 0, 0, 0, 0, p->depth, 32,
        AHB_SOCKET_FD, &sv[1]); /* xcb sends and closes sv[1] */
    xcb_flush(p->conn);
    /* the server writes a byte, then waits for the buffer */
    struct pollfd pf = { sv[0], POLLIN, 0 };
    uint8_t byte;
    bool sent = poll(&pf, 1, 2000) == 1 && read(sv[0], &byte, 1) == 1 &&
                ahb.send(b->ahb, sv[0]) == 0;
    close(sv[0]);
    xcb_generic_error_t *err = xcb_request_check(p->conn, ck);
    if (!sent || err) {
        free(err);
        b->pixmap = 0; /* not created */
        dri3_free_buf(p, b);
        return false;
    }
    b->w = w;
    b->h = h;
    return true;
}

static bool dri3_init(struct gl4a_presenter *p)
{
    if (!gl4a_env_bool("GL4ALL_DRI3", true) || !ahb_available())
        return false;
    const xcb_query_extension_reply_t *d = xcb_get_extension_data(p->conn, &xcb_dri3_id);
    const xcb_query_extension_reply_t *pr = xcb_get_extension_data(p->conn, &xcb_present_id);
    if (!d || !d->present || !pr || !pr->present)
        return false;
    xcb_dri3_query_version_reply_t *dv =
        xcb_dri3_query_version_reply(p->conn, xcb_dri3_query_version(p->conn, 1, 2), NULL);
    bool ok = dv && (dv->major_version > 1 || dv->minor_version >= 2);
    free(dv);
    xcb_present_query_version_reply_t *pv =
        xcb_present_query_version_reply(p->conn, xcb_present_query_version(p->conn, 1, 2), NULL);
    ok = ok && pv;
    free(pv);
    /* Present needs a window */
    xcb_get_window_attributes_reply_t *wa = xcb_get_window_attributes_reply(
        p->conn, xcb_get_window_attributes(p->conn, p->target), NULL);
    ok = ok && wa;
    free(wa);
    if (!ok)
        return false;
    p->present_eid = xcb_generate_id(p->conn);
    xcb_present_select_input(p->conn, p->present_eid, p->target,
                             XCB_PRESENT_EVENT_MASK_IDLE_NOTIFY |
                                 XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY);
    p->present_events = xcb_register_for_special_xge(p->conn, &xcb_present_id, p->present_eid, NULL);
    return p->present_events != NULL;
}

/* Marks buffers the server released and records completed presentations
 * (called with p->lock held). */
static void dri3_poll_idle(struct gl4a_presenter *p)
{
    xcb_generic_event_t *ev;
    while ((ev = xcb_poll_for_special_event(p->conn, p->present_events))) {
        xcb_present_generic_event_t *ge = (xcb_present_generic_event_t *)ev;
        if (ge->evtype == XCB_PRESENT_EVENT_IDLE_NOTIFY) {
            xcb_present_idle_notify_event_t *idle = (xcb_present_idle_notify_event_t *)ev;
            for (int i = 0; i < DRI3_BUFS; i++)
                if (p->bufs[i].pixmap == idle->pixmap)
                    p->bufs[i].in_use = false;
        } else if (ge->evtype == XCB_PRESENT_EVENT_COMPLETE_NOTIFY) {
            xcb_present_complete_notify_event_t *c = (xcb_present_complete_notify_event_t *)ev;
            if (c->kind == XCB_PRESENT_COMPLETE_KIND_PIXMAP)
                p->completed = c->serial;
        }
        free(ev);
    }
}

/* GL thread: copies the frame into a free buffer (called with p->lock held,
 * which it may release while waiting). Returns the buffer index, or -1. */
static int dri3_render(struct gl4a_presenter *p, struct gl4a_context *ctx, struct gl4a_surface *s)
{
    int idx = -1;
    double start = now_ms();
    for (;;) {
        dri3_poll_idle(p);
        for (int i = 0; i < DRI3_BUFS && idx < 0; i++)
            if (!p->bufs[i].in_use)
                idx = i;
        if (idx >= 0 || p->quit)
            break;
        if (now_ms() - start > 250.0) {
            /* the server never released a buffer: reuse the oldest anyway */
            GL4A_WARN_ONCE("presenter: X server did not release presented buffers");
            idx = (int)(p->serial % DRI3_BUFS);
            break;
        }
        pthread_mutex_unlock(&p->lock);
        usleep(500);
        pthread_mutex_lock(&p->lock);
    }
    if (idx < 0)
        return -1;
    struct dri3_buf *b = &p->bufs[idx];
    b->in_use = true;
    pthread_mutex_unlock(&p->lock);
    bool ok = (b->w == s->width && b->h == s->height) || dri3_alloc_buf(p, b, s->width, s->height);
    if (ok)
        ok = gl4a_surface_blit_to_texture(ctx, s, b->tex);
    pthread_mutex_lock(&p->lock);
    if (!ok) {
        b->in_use = false;
        return -1;
    }
    return idx;
}

/* ------------------------------------------------------------ output */

static void put_frame(struct gl4a_presenter *p, const uint8_t *pixels, int w, int h)
{
    size_t size = (size_t)w * h * 4;
    xcb_generic_event_t *ev;
    while ((ev = xcb_poll_for_event(p->conn)))
        handle_event(p, ev);
    struct shm_slot *sl = &p->slots[p->next_slot];
    /* wait until the server has finished reading this segment */
    while (sl->ptr && sl->busy && !p->dead && (ev = xcb_wait_for_event(p->conn)))
        handle_event(p, ev);
    if (p->dead)
        return;
    if (ensure_slot(p, sl, size)) {
        memcpy(sl->ptr, pixels, size);
        xcb_shm_put_image(p->conn, p->target, p->gc, w, h, 0, 0, w, h, 0, 0, p->depth,
                          XCB_IMAGE_FORMAT_Z_PIXMAP, 1 /* completion event */, sl->seg, 0);
        sl->busy = true;
        p->next_slot ^= 1;
    } else {
        /* plain PutImage in strips that fit the maximum request size */
        uint32_t max = xcb_get_maximum_request_length(p->conn) * 4 - 64;
        int rows = (int)(max / ((uint32_t)w * 4));
        if (rows < 1)
            rows = 1;
        for (int y = 0; y < h; y += rows) {
            int n = y + rows > h ? h - y : rows;
            xcb_put_image(p->conn, XCB_IMAGE_FORMAT_Z_PIXMAP, p->target, p->gc, w, n, 0, y, 0,
                          p->depth, (uint32_t)w * n * 4, pixels + (size_t)y * w * 4);
        }
    }
    xcb_flush(p->conn);
}

static void *presenter_main(void *arg)
{
    struct gl4a_presenter *p = arg;
    void *surf = p->es_surf ? p->es_surf : EGL_NO_SURFACE;
    if (!gl4a_egl.MakeCurrent(gl4a_drv.display, surf, surf, p->es_ctx)) {
        GL4A_ERROR("presenter: cannot make its ES context current");
        p->dead = true;
    }
    pthread_mutex_lock(&p->lock);
    for (;;) {
        struct frame *f = &p->frames[p->present_idx];
        while (!p->quit && !f->queued)
            pthread_cond_wait(&p->cond, &p->lock);
        if (p->quit && !f->queued)
            break;
        pthread_mutex_unlock(&p->lock);

        double t0 = p->profile ? now_ms() : 0;
        gl4a_egl.ClientWaitSyncKHR(gl4a_drv.display, f->sync, 0, EGL_FOREVER_KHR);
        double t1 = p->profile ? now_ms() : 0;
        gl4a_egl.DestroySyncKHR(gl4a_drv.display, f->sync);
        f->sync = NULL;
        if (!p->dead && f->buf >= 0) {
            xcb_present_pixmap(p->conn, p->target, p->bufs[f->buf].pixmap, ++p->serial, 0, 0, 0,
                               0, 0, 0, 0, XCB_PRESENT_OPTION_NONE, 0, 0, 0, 0, NULL);
            xcb_flush(p->conn);
            xcb_generic_event_t *ev;
            while ((ev = xcb_poll_for_event(p->conn)))
                handle_event(p, ev);
        } else if (!p->dead) {
            gl4a_es.glBindBuffer(GL_PIXEL_PACK_BUFFER, f->pbo);
            const uint8_t *px = gl4a_es.glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0,
                                                         (GLsizeiptr)f->w * f->h * 4,
                                                         GL_MAP_READ_BIT);
            if (px) {
                put_frame(p, px, f->w, f->h);
                gl4a_es.glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            }
            gl4a_es.glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        }

        pthread_mutex_lock(&p->lock);
        if (p->profile) {
            p->st_presented++;
            p->st_wait_ms += t1 - t0;
            p->st_put_ms += now_ms() - t1;
        }
        f->queued = false;
        p->present_idx = (p->present_idx + 1) % RING;
        pthread_cond_broadcast(&p->cond);
    }
    pthread_mutex_unlock(&p->lock);
    for (int i = 0; i < RING; i++)
        if (p->frames[i].pbo)
            gl4a_es.glDeleteBuffers(1, &p->frames[i].pbo);
    release_shm(p);
    for (int i = 0; i < DRI3_BUFS; i++)
        dri3_free_buf(p, &p->bufs[i]);
    gl4a_egl.MakeCurrent(gl4a_drv.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    return NULL;
}

/* ------------------------------------------------------------ API */

struct gl4a_presenter *gl4a_presenter_create(const char *display_name, uint32_t drawable)
{
    if (!gl4a_egl.CreateSyncKHR || !gl4a_egl.ClientWaitSyncKHR || !gl4a_caps.read_format_bgra)
        return NULL;
    struct gl4a_presenter *p = calloc(1, sizeof(*p));
    p->conn = xcb_connect(display_name, NULL);
    if (xcb_connection_has_error(p->conn)) {
        xcb_disconnect(p->conn);
        free(p);
        return NULL;
    }
    p->target = drawable;
    p->profile = gl4a_env_bool("GL4ALL_PROFILE", false);
    xcb_get_geometry_reply_t *g =
        xcb_get_geometry_reply(p->conn, xcb_get_geometry(p->conn, drawable), NULL);
    if (!g || (g->depth != 24 && g->depth != 32)) {
        free(g);
        xcb_disconnect(p->conn);
        free(p);
        return NULL;
    }
    p->depth = g->depth;
    free(g);
    const xcb_setup_t *setup = xcb_get_setup(p->conn);
    if (setup->image_byte_order != XCB_IMAGE_ORDER_LSB_FIRST) {
        xcb_disconnect(p->conn);
        free(p);
        return NULL;
    }
    p->gc = xcb_generate_id(p->conn);
    xcb_create_gc(p->conn, p->gc, drawable, 0, NULL);
    if (shm_available() && gl4a_env_bool("GL4ALL_XSHM", true)) {
        xcb_shm_query_version_reply_t *v =
            xcb_shm_query_version_reply(p->conn, xcb_shm_query_version(p->conn), NULL);
        const xcb_query_extension_reply_t *ext = xcb_get_extension_data(p->conn, &xcb_shm_id);
        p->use_shm = v != NULL && ext && ext->present;
        if (p->use_shm)
            p->completion_event = ext->first_event + XCB_SHM_COMPLETION;
        free(v);
    }
    p->dri3 = dri3_init(p);
    /* ES context in the shared group for mapping the pack buffers */
    EGLint attrs[] = { EGL_CONTEXT_MAJOR_VERSION_KHR, gl4a_drv.es_major,
                       EGL_CONTEXT_MINOR_VERSION_KHR, gl4a_drv.es_minor, EGL_NONE };
    p->es_ctx = gl4a_egl.CreateContext(gl4a_drv.display, gl4a_drv.config, gl4a_drv.root_ctx,
                                       attrs);
    if (!gl4a_caps.surfaceless) {
        static const EGLint pb[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
        p->es_surf = gl4a_egl.CreatePbufferSurface(gl4a_drv.display, gl4a_drv.config, pb);
    }
    if (p->es_ctx == EGL_NO_CONTEXT) {
        xcb_disconnect(p->conn);
        free(p);
        return NULL;
    }
    pthread_mutex_init(&p->lock, NULL);
    pthread_cond_init(&p->cond, NULL);
    if (pthread_create(&p->thread, NULL, presenter_main, p) != 0) {
        gl4a_egl.DestroyContext(gl4a_drv.display, p->es_ctx);
        xcb_disconnect(p->conn);
        free(p);
        return NULL;
    }
    pthread_mutex_lock(&live_lock);
    static bool registered;
    if (!registered) {
        atexit(stop_all_at_exit);
        registered = true;
    }
    p->next_live = live;
    live = p;
    pthread_mutex_unlock(&live_lock);
    GL4A_DEBUG("presenter: async presentation to 0x%x (%s)", drawable,
               p->dri3 ? "DRI3 hardware buffers" : p->use_shm ? "MIT-SHM" : "PutImage");
    return p;
}

bool gl4a_presenter_submit(struct gl4a_presenter *p, struct gl4a_context *ctx,
                           struct gl4a_surface *s, bool block)
{
    if (p->dead)
        return false;
    pthread_mutex_lock(&p->lock);
    struct frame *f = &p->frames[p->submit_idx];
    if (p->profile) {
        p->st_swaps++;
        profile_tick(p);
    }
    if (f->queued && !block) {
        /* mailbox mode (swap interval 0): the presenter is behind, drop this frame */
        if (p->profile)
            p->st_dropped++;
        pthread_mutex_unlock(&p->lock);
        return true;
    }
    while (f->queued && !p->quit) /* back-pressure: at most RING frames in flight */
        pthread_cond_wait(&p->cond, &p->lock);
    bool stopped = p->quit;
    f->buf = -1;
    if (!stopped && p->dri3) {
        f->buf = dri3_render(p, ctx, s);
        if (f->buf < 0) {
            GL4A_WARN("presenter: DRI3 presentation failed; copying frames instead");
            p->dri3 = false;
        }
    }
    pthread_mutex_unlock(&p->lock);
    if (stopped)
        return false;
    if (f->buf >= 0) {
        f->w = s->width;
        f->h = s->height;
        f->sync = gl4a_egl.CreateSyncKHR(gl4a_drv.display, EGL_SYNC_FENCE_KHR, NULL);
        gl4a_es.glFlush();
        if (!f->sync) {
            gl4a_es.glFinish();
            f->sync = gl4a_egl.CreateSyncKHR(gl4a_drv.display, EGL_SYNC_FENCE_KHR, NULL);
            if (!f->sync)
                return false;
        }
        pthread_mutex_lock(&p->lock);
        f->queued = true;
        p->submit_idx = (p->submit_idx + 1) % RING;
        pthread_cond_broadcast(&p->cond);
        pthread_mutex_unlock(&p->lock);
        return true;
    }

    size_t size = (size_t)s->width * s->height * 4;
    GLint prev = 0;
    gl4a_es.glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &prev);
    if (!f->pbo)
        gl4a_es.glGenBuffers(1, &f->pbo);
    if (f->size != size) {
        gl4a_es.glBindBuffer(GL_PIXEL_PACK_BUFFER, f->pbo);
        gl4a_es.glBufferData(GL_PIXEL_PACK_BUFFER, size, NULL, GL_STREAM_READ);
        f->size = size;
    }
    gl4a_es.glBindBuffer(GL_PIXEL_PACK_BUFFER, prev);
    if (!gl4a_surface_read_to_buffer(ctx, s, f->pbo, s->width * 4, true))
        return false;
    f->w = s->width;
    f->h = s->height;
    f->sync = gl4a_egl.CreateSyncKHR(gl4a_drv.display, EGL_SYNC_FENCE_KHR, NULL);
    gl4a_es.glFlush();
    if (!f->sync) {
        gl4a_es.glFinish();
        f->sync = gl4a_egl.CreateSyncKHR(gl4a_drv.display, EGL_SYNC_FENCE_KHR, NULL);
        if (!f->sync)
            return false;
    }
    pthread_mutex_lock(&p->lock);
    f->queued = true;
    p->submit_idx = (p->submit_idx + 1) % RING;
    pthread_cond_broadcast(&p->cond);
    pthread_mutex_unlock(&p->lock);
    return true;
}

void gl4a_presenter_wait_idle(struct gl4a_presenter *p)
{
    pthread_mutex_lock(&p->lock);
    for (int i = 0; i < RING; i++)
        while (p->frames[i].queued && !p->quit)
            pthread_cond_wait(&p->cond, &p->lock);
    if (p->dri3) {
        /* the server shows presented pixmaps asynchronously: wait until it
         * reports the last one complete, so the window contents are current
         * for X requests that follow (glXWaitGL, glFinish) */
        double start = now_ms();
        while (p->completed != p->serial && !p->quit && !p->dead && now_ms() - start < 500.0) {
            dri3_poll_idle(p);
            if (p->completed == p->serial)
                break;
            pthread_mutex_unlock(&p->lock);
            usleep(200);
            pthread_mutex_lock(&p->lock);
        }
    }
    pthread_mutex_unlock(&p->lock);
}

static void stop_thread(struct gl4a_presenter *p)
{
    pthread_mutex_lock(&p->lock);
    bool running = !p->quit;
    p->quit = true;
    pthread_cond_broadcast(&p->cond);
    pthread_mutex_unlock(&p->lock);
    if (running)
        pthread_join(p->thread, NULL);
}

void gl4a_presenter_destroy(struct gl4a_presenter *p)
{
    if (!p)
        return;
    pthread_mutex_lock(&live_lock);
    for (struct gl4a_presenter **it = &live; *it; it = &(*it)->next_live) {
        if (*it == p) {
            *it = p->next_live;
            break;
        }
    }
    pthread_mutex_unlock(&live_lock);
    stop_thread(p);
    gl4a_egl.DestroyContext(gl4a_drv.display, p->es_ctx);
    if (p->es_surf)
        gl4a_egl.DestroySurface(gl4a_drv.display, p->es_surf);
    if (p->present_events)
        xcb_unregister_for_special_event(p->conn, p->present_events);
    xcb_free_gc(p->conn, p->gc);
    xcb_disconnect(p->conn);
    pthread_mutex_destroy(&p->lock);
    pthread_cond_destroy(&p->cond);
    free(p);
}
