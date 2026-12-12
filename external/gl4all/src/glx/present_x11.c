/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Presents GL4ALL surfaces to X11 drawables: readback, then XShmPutImage or XPutImage. */
#include "present_x11.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef GL4ALL_HAVE_XSHM
#include <X11/extensions/XShm.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <dlfcn.h>
#endif

#ifdef GL4ALL_HAVE_XSHM
/* SysV shm is unavailable to Android apps; Termux provides it through
 * libandroid-shmem, which the X server side understands as well. */
struct shm_fns {
    int (*get)(key_t, size_t, int);
    void *(*at)(int, const void *, int);
    int (*dt)(const void *);
    int (*ctl)(int, int, struct shmid_ds *);
};
static struct shm_fns shm;
static int shm_state; /* 0 unknown, 1 available, -1 unavailable */

static bool shm_load(void)
{
    if (shm_state)
        return shm_state > 0;
    shm_state = -1;
    if (!gl4a_env_bool("GL4ALL_XSHM", true))
        return false;
    void *h = dlopen("libandroid-shmem.so", RTLD_NOW | RTLD_LOCAL);
    if (!h)
        return false;
    shm.get = dlsym(h, "shmget");
    shm.at = dlsym(h, "shmat");
    shm.dt = dlsym(h, "shmdt");
    shm.ctl = dlsym(h, "shmctl");
    if (shm.get && shm.at && shm.dt && shm.ctl)
        shm_state = 1;
    return shm_state > 0;
}

static int shm_error;
static int shm_error_handler(Display *dpy, XErrorEvent *ev)
{
    shm_error = 1;
    return 0;
}
#endif

void gl4a_x11_present_init(struct gl4a_x11_present *p, Display *dpy, Drawable target,
                           Visual *visual, int depth)
{
    memset(p, 0, sizeof(*p));
    p->dpy = dpy;
    p->target = target;
    p->visual = visual;
    p->depth = depth;
    p->gc = XCreateGC(dpy, target, 0, NULL);
}

static void release_image(struct gl4a_x11_present *p)
{
    if (!p->img)
        return;
#ifdef GL4ALL_HAVE_XSHM
    if (p->use_shm) {
        XShmDetach(p->dpy, &p->shm);
        XSync(p->dpy, False);
        p->img->data = NULL;
        XDestroyImage(p->img);
        shm.dt(p->shm.shmaddr);
        p->img = NULL;
        return;
    }
#endif
    free(p->img->data);
    p->img->data = NULL;
    XDestroyImage(p->img);
    p->img = NULL;
}

static bool ensure_image(struct gl4a_x11_present *p, int w, int h)
{
    if (p->img && p->w == w && p->h == h)
        return true;
    release_image(p);
    p->w = w;
    p->h = h;
#ifdef GL4ALL_HAVE_XSHM
    p->use_shm = false;
    if (shm_load() && XShmQueryExtension(p->dpy)) {
        p->img = XShmCreateImage(p->dpy, p->visual, p->depth, ZPixmap, NULL, &p->shm, w, h);
        if (p->img) {
            p->shm.shmid = shm.get(IPC_PRIVATE, (size_t)p->img->bytes_per_line * h,
                                   IPC_CREAT | 0600);
            if (p->shm.shmid >= 0) {
                p->shm.shmaddr = p->img->data = shm.at(p->shm.shmid, NULL, 0);
                p->shm.readOnly = False;
                shm_error = 0;
                XSync(p->dpy, False);
                int (*old)(Display *, XErrorEvent *) = XSetErrorHandler(shm_error_handler);
                XShmAttach(p->dpy, &p->shm);
                XSync(p->dpy, False);
                XSetErrorHandler(old);
                shm.ctl(p->shm.shmid, IPC_RMID, NULL);
                if (!shm_error && p->img->data != (char *)-1) {
                    p->use_shm = true;
                    GL4A_DEBUG("present: using MIT-SHM (%dx%d)", w, h);
                    return true;
                }
                if (p->img->data != (char *)-1)
                    shm.dt(p->img->data);
            }
            p->img->data = NULL;
            XDestroyImage(p->img);
            p->img = NULL;
        }
        GL4A_INFO("MIT-SHM unavailable, falling back to XPutImage");
        shm_state = -1;
    }
#endif
    char *data = malloc((size_t)w * h * 4);
    p->img = XCreateImage(p->dpy, p->visual, p->depth, ZPixmap, 0, data, w, h, 32, w * 4);
    if (!p->img) {
        free(data);
        return false;
    }
    return true;
}

static double now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1e3 + t.tv_nsec * 1e-6;
}

/* GL4ALL_PROFILE=1 prints average readback / put times every 120 frames. */
static void profile(double read_ms, double put_ms)
{
    static int enabled = -1, frames;
    static double rd, pt;
    if (enabled < 0)
        enabled = gl4a_env_bool("GL4ALL_PROFILE", false);
    if (!enabled)
        return;
    rd += read_ms;
    pt += put_ms;
    if (++frames == 120) {
        GL4A_INFO("present: readback %.2f ms, put %.2f ms (avg over %d frames)", rd / frames,
                  pt / frames, frames);
        frames = 0;
        rd = pt = 0;
    }
}

void gl4a_x11_present_frame(struct gl4a_x11_present *p, struct gl4a_context *ctx,
                            struct gl4a_surface *s)
{
    if (!ensure_image(p, s->width, s->height))
        return;
    double t0 = now_ms();
    /* 24/32-bit TrueColor with the usual masks is BGRA in memory (LSBFirst). */
    bool bgra = p->img->red_mask == 0xff0000 && p->img->byte_order == LSBFirst;
    if (!gl4a_surface_read(ctx, s, p->img->data, p->img->bytes_per_line, bgra, true))
        return;
    double t1 = now_ms();
#ifdef GL4ALL_HAVE_XSHM
    if (p->use_shm) {
        XShmPutImage(p->dpy, p->target, p->gc, p->img, 0, 0, 0, 0, s->width, s->height, False);
        XFlush(p->dpy);
        profile(t1 - t0, now_ms() - t1);
        return;
    }
#endif
    XPutImage(p->dpy, p->target, p->gc, p->img, 0, 0, 0, 0, s->width, s->height);
    XFlush(p->dpy);
    profile(t1 - t0, now_ms() - t1);
}

void gl4a_x11_present_fini(struct gl4a_x11_present *p)
{
    release_image(p);
    if (p->gc)
        XFreeGC(p->dpy, p->gc);
    p->gc = NULL;
}
