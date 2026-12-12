/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* EGL 1.5 front-end for desktop OpenGL, as a glvnd EGL vendor library
 * (libEGL_gl4all.so.0). Supports EGL_OPENGL_API and EGL_OPENGL_ES_API (ES 2.0 - 3.x)
 * on the X11 and Wayland platforms (window and pbuffer surfaces), the surfaceless
 * platform and the default display.
 *
 * Structures mirror glvnd's libeglabi.h (vendor ABI 0.x); EGL types come from
 * the Khronos headers. */
#include "gl4a_internal.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>

#ifdef GL4ALL_HAVE_GLX
#include "glx/present_x11.h"
#include "glx/presenter.h"
#include <X11/Xlib.h>
#endif

#ifdef GL4ALL_HAVE_WAYLAND
#include "egl/wayland.h"
#endif

#include <stdlib.h>
#include <string.h>
#include <time.h>

#define EXPORT __attribute__((visibility("default")))

#ifndef EGL_PLATFORM_SURFACELESS_MESA
#define EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#endif
#ifndef EGL_PLATFORM_X11_KHR
#define EGL_PLATFORM_X11_KHR 0x31D5
#endif
#ifndef EGL_PLATFORM_WAYLAND_KHR
#define EGL_PLATFORM_WAYLAND_KHR 0x31D8
#endif

#ifdef GL4ALL_HAVE_WAYLAND
#define WAYLAND_EXTS " EGL_KHR_platform_wayland EGL_EXT_platform_wayland"
#else
#define WAYLAND_EXTS ""
#endif
#define PLATFORM_EXTS \
    "EGL_KHR_platform_x11 EGL_EXT_platform_x11 EGL_MESA_platform_surfaceless" WAYLAND_EXTS

/* ------------------------------------------------------------ glvnd ABI */

typedef struct gl4a_egl_vendor vendor_t; /* __EGLvendorInfo, opaque */
typedef void (*ext_fn)(void);

struct egl_exports { /* __EGLapiExports */
    void (*threadInit)(void);
    EGLenum (*getCurrentApi)(void);
    vendor_t *(*getCurrentVendor)(void);
    EGLContext (*getCurrentContext)(void);
    EGLDisplay (*getCurrentDisplay)(void);
    EGLSurface (*getCurrentSurface)(EGLint readDraw);
    ext_fn (*fetchDispatchEntry)(vendor_t *dyn, int index);
    void (*setEGLError)(EGLint errorCode);
    EGLBoolean (*setLastVendor)(vendor_t *vendor);
    vendor_t *(*getVendorFromDisplay)(EGLDisplay dpy);
    vendor_t *(*getVendorFromDevice)(void *dev);
    EGLBoolean (*setVendorForDevice)(void *dev, vendor_t *vendor);
};

struct egl_imports { /* __EGLapiImports */
    EGLDisplay (*getPlatformDisplay)(EGLenum platform, void *native, const EGLAttrib *attribs);
    EGLBoolean (*getSupportsAPI)(EGLenum api);
    const char *(*getVendorString)(int name);
    void *(*getProcAddress)(const char *name);
    void *(*getDispatchAddress)(const char *name);
    void (*setDispatchIndex)(const char *name, int index);
    GLboolean (*isPatchSupported)(int type, int stubSize);
    GLboolean (*initiatePatch)(int type, int stubSize, void *lookup);
    void (*releasePatch)(void);
    void (*patchThreadAttach)(void);
    EGLenum (*findNativeDisplayPlatform)(void *native);
};

static const struct egl_exports *exports;
static __thread EGLint last_error = EGL_SUCCESS;

static EGLBoolean fail(EGLint err)
{
    last_error = err;
    if (exports)
        exports->setEGLError(err);
    return EGL_FALSE;
}

static EGLBoolean succeed(void)
{
    last_error = EGL_SUCCESS;
    if (exports)
        exports->setEGLError(EGL_SUCCESS);
    return EGL_TRUE;
}

static EGLint e_GetError(void)
{
    EGLint e = last_error;
    last_error = EGL_SUCCESS;
    return e;
}

/* ------------------------------------------------------------ objects */

struct egl_config {
    EGLint id;
    bool alpha, depth, stencil;
    EGLint samples;
};

static const struct egl_config configs[] = {
    { 1, true, true, true, 0 },  { 2, true, true, false, 0 }, { 3, true, false, false, 0 },
    { 4, false, true, true, 0 }, { 5, false, false, false, 0 }, { 6, true, true, true, 4 },
    { 7, false, true, true, 4 },
};
#define NUM_CONFIGS ((EGLint)(sizeof(configs) / sizeof(configs[0])))

struct egl_display {
    EGLenum platform;
    void *native;
#ifdef GL4ALL_HAVE_GLX
    Display *xdpy; /* X11 platform */
    bool own_xdpy;
#endif
#ifdef GL4ALL_HAVE_WAYLAND
    struct gl4a_wl_display *wl; /* Wayland platform */
#endif
    bool initialized;
    struct egl_display *next;
};

struct egl_context {
    struct gl4a_context *ctx;
    const struct egl_config *config;
    EGLint major, minor, profile, flags;
    bool destroyed; /* eglDestroyContext while current: freed once released */
};

struct egl_surface {
    struct gl4a_surface *surface;
    const struct egl_config *config;
    bool window;
    unsigned long xwin;
    struct egl_display *dpy;
    EGLint swap_interval;
    struct timespec last_swap;
#ifdef GL4ALL_HAVE_GLX
    struct gl4a_presenter *presenter;
    bool presenter_failed;
    struct gl4a_x11_present sync;
    bool sync_ready;
#endif
#ifdef GL4ALL_HAVE_WAYLAND
    struct gl4a_wl_window *wl;
#endif
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct egl_display *displays;
static __thread struct egl_context *current_ctx;

static struct egl_display *lookup_display(EGLDisplay d)
{
    pthread_mutex_lock(&lock);
    struct egl_display *it = displays;
    while (it && (EGLDisplay)it != d)
        it = it->next;
    pthread_mutex_unlock(&lock);
    return it;
}

static const struct egl_config *lookup_config(EGLConfig c)
{
    for (EGLint i = 0; i < NUM_CONFIGS; i++)
        if ((EGLConfig)&configs[i] == c)
            return &configs[i];
    return NULL;
}

#define CHECK_DISPLAY(d, init)                                         \
    struct egl_display *disp = lookup_display(d);                      \
    if (!disp)                                                         \
        return fail(EGL_BAD_DISPLAY);                                  \
    if ((init) && !disp->initialized)                                  \
        return fail(EGL_NOT_INITIALIZED);

/* ------------------------------------------------------------ displays */

static EGLDisplay get_platform_display(EGLenum platform, void *native, const EGLAttrib *attribs)
{
    GL4A_DEBUG("EGL: getPlatformDisplay(0x%x, %p)", platform, native);
    if (platform != EGL_PLATFORM_X11_KHR && platform != EGL_PLATFORM_SURFACELESS_MESA &&
        platform != EGL_PLATFORM_WAYLAND_KHR && platform != EGL_NONE)
        return EGL_NO_DISPLAY;
#ifndef GL4ALL_HAVE_GLX
    if (platform == EGL_PLATFORM_X11_KHR)
        return EGL_NO_DISPLAY;
#endif
#ifndef GL4ALL_HAVE_WAYLAND
    if (platform == EGL_PLATFORM_WAYLAND_KHR)
        return EGL_NO_DISPLAY;
#endif
    pthread_mutex_lock(&lock);
    struct egl_display *d = displays;
    while (d && !(d->platform == platform && d->native == native))
        d = d->next;
    if (!d) {
        d = calloc(1, sizeof(*d));
        d->platform = platform;
        d->native = native;
        d->next = displays;
        displays = d;
    }
    pthread_mutex_unlock(&lock);
    return (EGLDisplay)d;
}

static EGLBoolean e_Initialize(EGLDisplay dpy, EGLint *major, EGLint *minor)
{
    CHECK_DISPLAY(dpy, false);
    if (!gl4a_driver_init())
        return fail(EGL_NOT_INITIALIZED);
#ifdef GL4ALL_HAVE_GLX
    if (disp->platform == EGL_PLATFORM_X11_KHR && !disp->xdpy) {
        disp->xdpy = disp->native;
        if (!disp->xdpy) {
            disp->xdpy = XOpenDisplay(NULL);
            disp->own_xdpy = disp->xdpy != NULL;
            if (!disp->xdpy)
                return fail(EGL_NOT_INITIALIZED);
        }
    }
#endif
#ifdef GL4ALL_HAVE_WAYLAND
    if (disp->platform == EGL_PLATFORM_WAYLAND_KHR && !disp->wl) {
        disp->wl = gl4a_wl_display_open(disp->native);
        if (!disp->wl)
            return fail(EGL_NOT_INITIALIZED);
    }
#endif
    disp->initialized = true;
    if (major)
        *major = 1;
    if (minor)
        *minor = 5;
    return succeed();
}

static EGLBoolean e_Terminate(EGLDisplay dpy)
{
    CHECK_DISPLAY(dpy, false);
    disp->initialized = false;
    return succeed();
}

static const char *e_QueryString(EGLDisplay dpy, EGLint name)
{
    if (dpy == EGL_NO_DISPLAY && name == EGL_EXTENSIONS)
        return "EGL_EXT_platform_base EGL_EXT_device_base EGL_EXT_device_enumeration "
               "EGL_EXT_device_query " PLATFORM_EXTS;
    struct egl_display *disp = lookup_display(dpy);
    if (!disp) {
        fail(EGL_BAD_DISPLAY);
        return NULL;
    }
    switch (name) {
    case EGL_VENDOR: return "GL4ALL";
    case EGL_VERSION: return "1.5 GL4ALL";
    case EGL_CLIENT_APIS: return "OpenGL OpenGL_ES";
    case EGL_EXTENSIONS:
        return "EGL_KHR_create_context EGL_KHR_create_context_no_error EGL_KHR_surfaceless_context "
               "EGL_KHR_no_config_context EGL_KHR_get_all_proc_addresses "
               "EGL_KHR_client_get_all_proc_addresses EGL_EXT_create_context_robustness";
    }
    fail(EGL_BAD_PARAMETER);
    return NULL;
}

/* ------------------------------------------------------------ configs */

static EGLint visual_id(struct egl_display *d, const struct egl_config *c)
{
    if (d->platform == EGL_PLATFORM_WAYLAND_KHR) /* DRM fourcc, as Mesa: AR24 / XR24 */
        return c->alpha ? 0x34325241 : 0x34325258;
#ifdef GL4ALL_HAVE_GLX
    if (d->xdpy)
        return (EGLint)XVisualIDFromVisual(DefaultVisual(d->xdpy, DefaultScreen(d->xdpy)));
#endif
    return 0;
}

static bool config_attrib(struct egl_display *d, const struct egl_config *c, EGLint attr,
                          EGLint *v)
{
    bool x11 = d->platform == EGL_PLATFORM_X11_KHR;
    bool windows = x11 || d->platform == EGL_PLATFORM_WAYLAND_KHR;
    switch (attr) {
    case EGL_BUFFER_SIZE: *v = c->alpha ? 32 : 24; return true;
    case EGL_RED_SIZE: case EGL_GREEN_SIZE: case EGL_BLUE_SIZE: *v = 8; return true;
    case EGL_ALPHA_SIZE: *v = c->alpha ? 8 : 0; return true;
    case EGL_DEPTH_SIZE: *v = c->depth ? 24 : 0; return true;
    case EGL_STENCIL_SIZE: *v = c->stencil ? 8 : 0; return true;
    case EGL_SAMPLES: *v = c->samples; return true;
    case EGL_SAMPLE_BUFFERS: *v = c->samples ? 1 : 0; return true;
    case EGL_CONFIG_ID: *v = c->id; return true;
    case EGL_CONFIG_CAVEAT: *v = EGL_NONE; return true;
    case EGL_COLOR_BUFFER_TYPE: *v = EGL_RGB_BUFFER; return true;
    case EGL_LUMINANCE_SIZE: case EGL_ALPHA_MASK_SIZE: case EGL_LEVEL: *v = 0; return true;
    case EGL_RENDERABLE_TYPE: case EGL_CONFORMANT:
        *v = EGL_OPENGL_BIT | EGL_OPENGL_ES2_BIT | EGL_OPENGL_ES3_BIT;
        return true;
    case EGL_SURFACE_TYPE: *v = (windows ? EGL_WINDOW_BIT : 0) | EGL_PBUFFER_BIT; return true;
    case EGL_NATIVE_RENDERABLE: *v = EGL_FALSE; return true;
    case EGL_NATIVE_VISUAL_ID: *v = windows ? visual_id(d, c) : 0; return true;
    case EGL_NATIVE_VISUAL_TYPE: *v = x11 ? 4 /* X11 TrueColor */ : EGL_NONE; return true;
    case EGL_MAX_PBUFFER_WIDTH: case EGL_MAX_PBUFFER_HEIGHT:
        *v = gl4a_caps.max_texture_size;
        return true;
    case EGL_MAX_PBUFFER_PIXELS: *v = 4096 * 4096; return true;
    case EGL_MIN_SWAP_INTERVAL: *v = 0; return true;
    case EGL_MAX_SWAP_INTERVAL: *v = 8; return true;
    case EGL_TRANSPARENT_TYPE: *v = EGL_NONE; return true;
    case EGL_TRANSPARENT_RED_VALUE: case EGL_TRANSPARENT_GREEN_VALUE:
    case EGL_TRANSPARENT_BLUE_VALUE: *v = 0; return true;
    case EGL_BIND_TO_TEXTURE_RGB: case EGL_BIND_TO_TEXTURE_RGBA: *v = EGL_FALSE; return true;
    }
    return false;
}

static bool config_matches(struct egl_display *d, const struct egl_config *c, const EGLint *attrs)
{
    for (int i = 0; attrs && attrs[i] != EGL_NONE; i += 2) {
        EGLint a = attrs[i], want = attrs[i + 1], v;
        if (want == EGL_DONT_CARE)
            continue;
        if (a == EGL_CONFIG_ID) {
            if (c->id != want)
                return false;
            continue;
        }
        if (!config_attrib(d, c, a, &v))
            continue;
        switch (a) {
        case EGL_RENDERABLE_TYPE: case EGL_SURFACE_TYPE: case EGL_CONFORMANT:
            if ((v & want) != want)
                return false;
            break;
        case EGL_CONFIG_CAVEAT: case EGL_COLOR_BUFFER_TYPE: case EGL_NATIVE_RENDERABLE:
        case EGL_TRANSPARENT_TYPE: case EGL_LEVEL: case EGL_NATIVE_VISUAL_TYPE:
            if (v != want)
                return false;
            break;
        case EGL_MAX_PBUFFER_WIDTH: case EGL_MAX_PBUFFER_HEIGHT: case EGL_MAX_PBUFFER_PIXELS:
        case EGL_NATIVE_VISUAL_ID: case EGL_MIN_SWAP_INTERVAL: case EGL_MAX_SWAP_INTERVAL:
            break; /* ignored for matching */
        default:
            if (v < want)
                return false;
        }
    }
    return true;
}

static EGLBoolean e_GetConfigs(EGLDisplay dpy, EGLConfig *out, EGLint size, EGLint *num)
{
    CHECK_DISPLAY(dpy, true);
    if (!num)
        return fail(EGL_BAD_PARAMETER);
    EGLint n = 0;
    for (EGLint i = 0; i < NUM_CONFIGS; i++) {
        if (out && n < size)
            out[n] = (EGLConfig)&configs[i];
        n++;
    }
    *num = out ? (n < size ? n : size) : n;
    return succeed();
}

static EGLBoolean e_ChooseConfig(EGLDisplay dpy, const EGLint *attrs, EGLConfig *out,
                                 EGLint size, EGLint *num)
{
    CHECK_DISPLAY(dpy, true);
    if (!num)
        return fail(EGL_BAD_PARAMETER);
    /* EGL defaults: EGL_SURFACE_TYPE = WINDOW_BIT, EGL_RENDERABLE_TYPE = ES_BIT;
     * requests for ES-only configs naturally match nothing here. */
    bool surface_type_given = false;
    for (int i = 0; attrs && attrs[i] != EGL_NONE; i += 2)
        surface_type_given |= attrs[i] == EGL_SURFACE_TYPE;
    EGLint n = 0;
    for (EGLint i = 0; i < NUM_CONFIGS; i++) {
        const struct egl_config *c = &configs[i];
        if (!config_matches(disp, c, attrs))
            continue;
        if (!surface_type_given && disp->platform != EGL_PLATFORM_X11_KHR)
            ; /* window bit unavailable off X11: don't filter on the default */
        if (out && n < size)
            out[n] = (EGLConfig)c;
        n++;
    }
    *num = out ? (n < size ? n : size) : n;
    return succeed();
}

static EGLBoolean e_GetConfigAttrib(EGLDisplay dpy, EGLConfig config, EGLint attr, EGLint *v)
{
    CHECK_DISPLAY(dpy, true);
    const struct egl_config *c = lookup_config(config);
    if (!c)
        return fail(EGL_BAD_CONFIG);
    if (!config_attrib(disp, c, attr, v))
        return fail(EGL_BAD_ATTRIBUTE);
    return succeed();
}

/* ------------------------------------------------------------ surfaces */

#ifdef GL4ALL_HAVE_GLX
static void x11_present(struct egl_surface *es, struct gl4a_context *ctx)
{
    struct gl4a_surface *s = es->surface;
    if (!es->presenter_failed && gl4a_env_bool("GL4ALL_ASYNC_PRESENT", true)) {
        if (!es->presenter)
            es->presenter = gl4a_presenter_create(DisplayString(es->dpy->xdpy), (uint32_t)es->xwin);
        if (!es->presenter)
            es->presenter_failed = true;
        else if (gl4a_presenter_submit(es->presenter, ctx, s, es->swap_interval > 0))
            return;
    }
    if (!es->sync_ready) {
        XWindowAttributes wa;
        Visual *vis = DefaultVisual(es->dpy->xdpy, DefaultScreen(es->dpy->xdpy));
        int depth = DefaultDepth(es->dpy->xdpy, DefaultScreen(es->dpy->xdpy));
        if (XGetWindowAttributes(es->dpy->xdpy, es->xwin, &wa)) {
            vis = wa.visual;
            depth = wa.depth;
        }
        gl4a_x11_present_init(&es->sync, es->dpy->xdpy, es->xwin, vis, depth);
        es->sync_ready = true;
    }
    gl4a_x11_present_frame(&es->sync, ctx, s);
}
#endif

static void window_present(struct gl4a_surface *s, struct gl4a_context *ctx)
{
    struct egl_surface *es = s->user;
    if (!es || !es->window)
        return;
#ifdef GL4ALL_HAVE_WAYLAND
    if (es->wl) {
        gl4a_wl_window_present(es->wl, ctx, s, es->swap_interval);
        return;
    }
#endif
#ifdef GL4ALL_HAVE_GLX
    x11_present(es, ctx);
#endif
}

static void window_destroy_user(struct gl4a_surface *s)
{
    struct egl_surface *es = s->user;
    if (!es)
        return;
#ifdef GL4ALL_HAVE_WAYLAND
    gl4a_wl_window_destroy(es->wl);
#endif
#ifdef GL4ALL_HAVE_GLX
    gl4a_presenter_destroy(es->presenter);
    if (es->sync_ready)
        gl4a_x11_present_fini(&es->sync);
#endif
    free(es);
}

/* follows the size of the native window */
static void window_refresh_size(struct egl_surface *es)
{
    if (!es->window)
        return;
    int w = 0, h = 0;
#ifdef GL4ALL_HAVE_WAYLAND
    if (es->wl) {
        if (gl4a_wl_window_size(es->wl, &w, &h) &&
            (w != es->surface->width || h != es->surface->height))
            gl4a_surface_resize(es->surface, w, h);
        return;
    }
#endif
#ifdef GL4ALL_HAVE_GLX
    Window root;
    int x, y;
    unsigned uw, uh, bw, depth;
    if (XGetGeometry(es->dpy->xdpy, es->xwin, &root, &x, &y, &uw, &uh, &bw, &depth) &&
        ((int)uw != es->surface->width || (int)uh != es->surface->height))
        gl4a_surface_resize(es->surface, (int)uw, (int)uh);
#endif
    (void)w;
    (void)h;
}

static struct egl_surface *new_surface(struct egl_display *d, const struct egl_config *c, int w,
                                       int h, bool window)
{
    struct egl_surface *es = calloc(1, sizeof(*es));
    es->config = c;
    es->dpy = d;
    es->window = window;
    es->swap_interval = gl4a_default_swap_interval();
    es->surface = gl4a_surface_create(w, h, c->samples, c->alpha, c->depth, c->stencil, window);
    es->surface->user = es;
    if (window) {
        es->surface->present = window_present;
        es->surface->destroy_user = window_destroy_user;
    } else {
        es->surface->destroy_user = NULL;
    }
    return es;
}

/* xwin: X11 Window; wl_win: struct wl_egl_window * */
static EGLSurface create_window(struct egl_display *disp, EGLConfig config, unsigned long xwin,
                                void *wl_win)
{
    const struct egl_config *c = lookup_config(config);
    if (!c) {
        fail(EGL_BAD_CONFIG);
        return EGL_NO_SURFACE;
    }
#ifdef GL4ALL_HAVE_WAYLAND
    if (disp->platform == EGL_PLATFORM_WAYLAND_KHR) {
        struct gl4a_wl_window *ww = gl4a_wl_window_create(disp->wl, wl_win, c->alpha);
        int w, h;
        if (!ww || !gl4a_wl_window_size(ww, &w, &h)) {
            gl4a_wl_window_destroy(ww);
            fail(EGL_BAD_NATIVE_WINDOW);
            return EGL_NO_SURFACE;
        }
        struct egl_surface *es = new_surface(disp, c, w, h, true);
        es->wl = ww;
        succeed();
        return (EGLSurface)es;
    }
#endif
#ifdef GL4ALL_HAVE_GLX
    if (!disp->xdpy || !xwin) {
        fail(EGL_BAD_NATIVE_WINDOW);
        return EGL_NO_SURFACE;
    }
    Window root;
    int x, y;
    unsigned w, h, bw, depth;
    if (!XGetGeometry(disp->xdpy, xwin, &root, &x, &y, &w, &h, &bw, &depth)) {
        fail(EGL_BAD_NATIVE_WINDOW);
        return EGL_NO_SURFACE;
    }
    struct egl_surface *es = new_surface(disp, c, (int)w, (int)h, true);
    es->xwin = xwin;
    succeed();
    return (EGLSurface)es;
#else
    fail(EGL_BAD_MATCH);
    return EGL_NO_SURFACE;
#endif
}

static EGLSurface e_CreateWindowSurface(EGLDisplay dpy, EGLConfig config, EGLNativeWindowType win,
                                        const EGLint *attrs)
{
    struct egl_display *disp = lookup_display(dpy);
    if (!disp || !disp->initialized) {
        fail(disp ? EGL_NOT_INITIALIZED : EGL_BAD_DISPLAY);
        return EGL_NO_SURFACE;
    }
    return create_window(disp, config, (unsigned long)(uintptr_t)win, (void *)win);
}

static EGLSurface e_CreatePlatformWindowSurface(EGLDisplay dpy, EGLConfig config, void *win,
                                                const EGLAttrib *attrs)
{
    struct egl_display *disp = lookup_display(dpy);
    if (!disp || !disp->initialized) {
        fail(disp ? EGL_NOT_INITIALIZED : EGL_BAD_DISPLAY);
        return EGL_NO_SURFACE;
    }
    /* X11: native_window points at an X Window; Wayland: it is the wl_egl_window */
    if (disp->platform == EGL_PLATFORM_WAYLAND_KHR)
        return create_window(disp, config, 0, win);
    return create_window(disp, config, win ? *(unsigned long *)win : 0, NULL);
}

static EGLSurface e_CreatePbufferSurface(EGLDisplay dpy, EGLConfig config, const EGLint *attrs)
{
    struct egl_display *disp = lookup_display(dpy);
    const struct egl_config *c = lookup_config(config);
    if (!disp || !disp->initialized || !c) {
        fail(!disp ? EGL_BAD_DISPLAY : !disp->initialized ? EGL_NOT_INITIALIZED : EGL_BAD_CONFIG);
        return EGL_NO_SURFACE;
    }
    int w = 0, h = 0;
    for (int i = 0; attrs && attrs[i] != EGL_NONE; i += 2) {
        if (attrs[i] == EGL_WIDTH)
            w = attrs[i + 1];
        else if (attrs[i] == EGL_HEIGHT)
            h = attrs[i + 1];
    }
    struct egl_surface *es = new_surface(disp, c, w > 0 ? w : 1, h > 0 ? h : 1, false);
    succeed();
    return (EGLSurface)es;
}

static EGLSurface e_CreatePixmapSurface(EGLDisplay dpy, EGLConfig config, EGLNativePixmapType p,
                                        const EGLint *attrs)
{
    fail(EGL_BAD_MATCH);
    return EGL_NO_SURFACE;
}

static EGLBoolean e_DestroySurface(EGLDisplay dpy, EGLSurface surface)
{
    CHECK_DISPLAY(dpy, true);
    struct egl_surface *es = surface;
    if (!es)
        return fail(EGL_BAD_SURFACE);
    struct gl4a_surface *s = es->surface;
    if (!es->window) {
        free(es);
        s->user = NULL;
    }
    gl4a_surface_unref(s);
    return succeed();
}

static EGLBoolean e_QuerySurface(EGLDisplay dpy, EGLSurface surface, EGLint attr, EGLint *v)
{
    CHECK_DISPLAY(dpy, true);
    struct egl_surface *es = surface;
    if (!es)
        return fail(EGL_BAD_SURFACE);
    window_refresh_size(es);
    switch (attr) {
    case EGL_WIDTH: *v = es->surface->width; break;
    case EGL_HEIGHT: *v = es->surface->height; break;
    case EGL_CONFIG_ID: *v = es->config->id; break;
    case EGL_RENDER_BUFFER: *v = es->window ? EGL_BACK_BUFFER : EGL_BACK_BUFFER; break;
    case EGL_SWAP_BEHAVIOR: *v = EGL_BUFFER_DESTROYED; break;
    case EGL_MULTISAMPLE_RESOLVE: *v = EGL_MULTISAMPLE_RESOLVE_DEFAULT; break;
    case EGL_LARGEST_PBUFFER: *v = EGL_FALSE; break;
    case EGL_TEXTURE_FORMAT: case EGL_TEXTURE_TARGET: *v = EGL_NO_TEXTURE; break;
    case EGL_MIPMAP_TEXTURE: case EGL_MIPMAP_LEVEL: *v = 0; break;
    case EGL_HORIZONTAL_RESOLUTION: case EGL_VERTICAL_RESOLUTION: case EGL_PIXEL_ASPECT_RATIO:
        *v = EGL_UNKNOWN;
        break;
    default:
        return fail(EGL_BAD_ATTRIBUTE);
    }
    return succeed();
}

static EGLBoolean e_SurfaceAttrib(EGLDisplay dpy, EGLSurface surface, EGLint attr, EGLint value)
{
    CHECK_DISPLAY(dpy, true);
    return succeed(); /* swap behavior / resolve hints are ignored */
}

/* ------------------------------------------------------------ contexts */

static EGLContext e_CreateContext(EGLDisplay dpy, EGLConfig config, EGLContext share,
                                  const EGLint *attrs)
{
    struct egl_display *disp = lookup_display(dpy);
    if (!disp || !disp->initialized) {
        fail(disp ? EGL_NOT_INITIALIZED : EGL_BAD_DISPLAY);
        return EGL_NO_CONTEXT;
    }
    /* OpenGL ES 2.0 - 3.x contexts use the driver's own API (es_profile.c) */
    bool es = exports && exports->getCurrentApi() == EGL_OPENGL_ES_API;
    if (exports && !es && exports->getCurrentApi() != EGL_OPENGL_API) {
        fail(EGL_BAD_MATCH);
        return EGL_NO_CONTEXT;
    }
    EGLint major = 1, minor = 0, profile = EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, flags = 0;
    for (int i = 0; attrs && attrs[i] != EGL_NONE; i += 2) {
        EGLint v = attrs[i + 1];
        switch (attrs[i]) {
        case EGL_CONTEXT_MAJOR_VERSION: major = v; break;
        case EGL_CONTEXT_MINOR_VERSION: minor = v; break;
        case EGL_CONTEXT_OPENGL_PROFILE_MASK: profile = v; break;
        case EGL_CONTEXT_OPENGL_DEBUG: if (v) flags |= GL_CONTEXT_FLAG_DEBUG_BIT; break;
        case EGL_CONTEXT_OPENGL_FORWARD_COMPATIBLE:
            if (v) flags |= GL_CONTEXT_FLAG_FORWARD_COMPATIBLE_BIT;
            break;
        case EGL_CONTEXT_FLAGS_KHR:
            if (v & EGL_CONTEXT_OPENGL_DEBUG_BIT_KHR) flags |= GL_CONTEXT_FLAG_DEBUG_BIT;
            if (v & EGL_CONTEXT_OPENGL_FORWARD_COMPATIBLE_BIT_KHR)
                flags |= GL_CONTEXT_FLAG_FORWARD_COMPATIBLE_BIT;
            break;
        }
    }
    if (es ? major < 2 || major * 10 + minor > gl4a_caps.es_major * 10 + gl4a_caps.es_minor
           : major * 10 + minor > gl4a_caps.gl_major * 10 + gl4a_caps.gl_minor) {
        if (es)
            GL4A_WARN("app requested OpenGL ES %d.%d; this device supports ES %d.%d", major,
                      minor, gl4a_caps.es_major, gl4a_caps.es_minor);
        fail(EGL_BAD_MATCH);
        return EGL_NO_CONTEXT;
    }
    struct egl_context *sh = share;
    /* as in GLX: compatibility profile and versions below 3.2 get a compatibility context */
    bool compat = !es && !(flags & GL_CONTEXT_FLAG_FORWARD_COMPATIBLE_BIT) &&
                  ((profile & EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT) ||
                   major * 10 + minor < 32) &&
                  gl4a_env_bool("GL4ALL_COMPAT", true);
    struct gl4a_context *ctx = gl4a_context_create(
        gl4a_caps.gl_major, gl4a_caps.gl_minor, flags,
        compat ? GL_CONTEXT_COMPATIBILITY_PROFILE_BIT : GL_CONTEXT_CORE_PROFILE_BIT,
        sh ? sh->ctx : NULL);
    if (!ctx) {
        fail(EGL_BAD_ALLOC);
        return EGL_NO_CONTEXT;
    }
    ctx->es_api = es;
    GL4A_DEBUG("EGL: created %s %d.%d context", es ? "OpenGL ES" : "OpenGL", major, minor);
    struct egl_context *ec = calloc(1, sizeof(*ec));
    ec->ctx = ctx;
    ec->config = lookup_config(config);
    ec->major = major;
    ec->minor = minor;
    ec->profile = profile;
    ec->flags = flags;
    succeed();
    return (EGLContext)ec;
}

static EGLBoolean e_DestroyContext(EGLDisplay dpy, EGLContext context)
{
    CHECK_DISPLAY(dpy, true);
    struct egl_context *ec = context;
    if (!ec)
        return fail(EGL_BAD_CONTEXT);
    if (current_ctx == ec) {
        /* EGL 1.5 3.7.1.2: deletion waits until the context is no longer current */
        ec->destroyed = true;
        return succeed();
    }
    gl4a_context_destroy(ec->ctx);
    free(ec);
    return succeed();
}

/* After the thread's current context changed: free the old one if it was deleted. */
static void release_old_context(struct egl_context *old)
{
    if (old && old != current_ctx && old->destroyed) {
        gl4a_context_destroy(old->ctx);
        free(old);
    }
}

static EGLBoolean e_MakeCurrent(EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext context)
{
    struct egl_context *ec = context;
    struct egl_context *old = current_ctx;
    if (!ec) {
        gl4a_make_current(NULL, NULL, NULL);
        current_ctx = NULL;
        release_old_context(old);
        return succeed();
    }
    CHECK_DISPLAY(dpy, true);
    struct egl_surface *d = draw, *r = read;
    if (d)
        window_refresh_size(d);
    if (r && r != d)
        window_refresh_size(r);
    if (!gl4a_make_current(ec->ctx, d ? d->surface : NULL, r ? r->surface : NULL))
        return fail(EGL_BAD_ACCESS);
    current_ctx = ec;
    release_old_context(old);
    return succeed();
}

static EGLBoolean e_QueryContext(EGLDisplay dpy, EGLContext context, EGLint attr, EGLint *v)
{
    CHECK_DISPLAY(dpy, true);
    struct egl_context *ec = context;
    if (!ec)
        return fail(EGL_BAD_CONTEXT);
    switch (attr) {
    case EGL_CONFIG_ID: *v = ec->config ? ec->config->id : 0; break;
    case EGL_CONTEXT_CLIENT_TYPE: *v = ec->ctx->es_api ? EGL_OPENGL_ES_API : EGL_OPENGL_API; break;
    case EGL_CONTEXT_CLIENT_VERSION: *v = ec->ctx->es_api ? ec->major : gl4a_caps.gl_major; break;
    case EGL_RENDER_BUFFER: *v = EGL_BACK_BUFFER; break;
    default:
        return fail(EGL_BAD_ATTRIBUTE);
    }
    return succeed();
}

/* ------------------------------------------------------------ swapping */

static void pace(struct egl_surface *es)
{
    if (es->swap_interval <= 0)
        return;
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    double frame = 1e9 / 60.0 * es->swap_interval;
    double last = es->last_swap.tv_sec * 1e9 + es->last_swap.tv_nsec;
    double cur = now.tv_sec * 1e9 + now.tv_nsec;
    double target = last + frame;
    if (last > 0 && cur < target) {
        struct timespec ts = { (time_t)(target / 1e9), (long)((long long)target % 1000000000LL) };
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL);
        cur = target;
    }
    es->last_swap.tv_sec = (time_t)(cur / 1e9);
    es->last_swap.tv_nsec = (long)((long long)cur % 1000000000LL);
}

static EGLBoolean e_SwapBuffers(EGLDisplay dpy, EGLSurface surface)
{
    CHECK_DISPLAY(dpy, true);
    struct egl_surface *es = surface;
    struct gl4a_context *ctx = gl4a_current;
    if (!es)
        return fail(EGL_BAD_SURFACE);
    if (!ctx || (ctx->draw_surface != es->surface))
        return fail(EGL_BAD_SURFACE);
    if (!es->window)
        return succeed(); /* pbuffers: no-op */
    gl4a_es.glFlush();
#ifdef GL4ALL_HAVE_WAYLAND
    if (!es->wl) /* Wayland paces with the compositor's frame callbacks */
#endif
        pace(es);
    window_present(es->surface, ctx);
    window_refresh_size(es);
    gl4a_surface_throttle(es->surface);
    gl4a_bind_default_fbos(ctx);
    return succeed();
}

static EGLBoolean e_SwapInterval(EGLDisplay dpy, EGLint interval)
{
    CHECK_DISPLAY(dpy, true);
    struct gl4a_context *ctx = gl4a_current;
    if (!ctx || !ctx->draw_surface)
        return fail(EGL_BAD_SURFACE);
    struct egl_surface *es = ctx->draw_surface->user;
    if (es)
        es->swap_interval = gl4a_app_swap_interval(interval);
    return succeed();
}

static EGLBoolean e_WaitClient(void)
{
    if (gl4a_current)
        gl4a_es.glFinish();
    return succeed();
}

static EGLBoolean e_WaitNative(EGLint engine)
{
    return succeed();
}

static EGLBoolean e_ReleaseThread(void)
{
    struct egl_context *old = current_ctx;
    gl4a_make_current(NULL, NULL, NULL);
    current_ctx = NULL;
    release_old_context(old);
    return succeed();
}

static EGLBoolean e_BindTexImage(EGLDisplay dpy, EGLSurface s, EGLint buffer)
{
    return fail(EGL_BAD_MATCH);
}

static EGLBoolean e_ReleaseTexImage(EGLDisplay dpy, EGLSurface s, EGLint buffer)
{
    return fail(EGL_BAD_MATCH);
}

static EGLBoolean e_CopyBuffers(EGLDisplay dpy, EGLSurface s, EGLNativePixmapType target)
{
    return fail(EGL_BAD_NATIVE_PIXMAP);
}

/* ------------------------------------------------------------ sync objects
 * EGL fence syncs are GL fences created in the current context. */

struct egl_sync {
    GLsync fence;
    EGLenum type;
};

static EGLSync e_CreateSync(EGLDisplay dpy, EGLenum type, const EGLAttrib *attrs)
{
    struct egl_display *disp = lookup_display(dpy);
    if (!disp || !disp->initialized) {
        fail(disp ? EGL_NOT_INITIALIZED : EGL_BAD_DISPLAY);
        return EGL_NO_SYNC;
    }
    if (type != EGL_SYNC_FENCE || !gl4a_current) {
        fail(type != EGL_SYNC_FENCE ? EGL_BAD_ATTRIBUTE : EGL_BAD_MATCH);
        return EGL_NO_SYNC;
    }
    struct egl_sync *sy = calloc(1, sizeof(*sy));
    sy->type = type;
    sy->fence = gl4a_es.glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    gl4a_es.glFlush();
    succeed();
    return (EGLSync)sy;
}

static EGLBoolean e_DestroySync(EGLDisplay dpy, EGLSync sync)
{
    struct egl_sync *sy = sync;
    if (!sy)
        return fail(EGL_BAD_PARAMETER);
    if (gl4a_current)
        gl4a_es.glDeleteSync(sy->fence);
    free(sy);
    return succeed();
}

static EGLint e_ClientWaitSync(EGLDisplay dpy, EGLSync sync, EGLint flags, EGLTime timeout)
{
    struct egl_sync *sy = sync;
    if (!sy || !gl4a_current) {
        fail(sy ? EGL_BAD_MATCH : EGL_BAD_PARAMETER);
        return EGL_FALSE;
    }
    GLenum r = gl4a_es.glClientWaitSync(sy->fence,
                                        (flags & EGL_SYNC_FLUSH_COMMANDS_BIT) ? GL_SYNC_FLUSH_COMMANDS_BIT : 0,
                                        timeout == EGL_FOREVER ? GL_TIMEOUT_IGNORED : timeout);
    succeed();
    return r == GL_TIMEOUT_EXPIRED ? EGL_TIMEOUT_EXPIRED : EGL_CONDITION_SATISFIED;
}

static EGLBoolean e_WaitSync(EGLDisplay dpy, EGLSync sync, EGLint flags)
{
    struct egl_sync *sy = sync;
    if (!sy || !gl4a_current)
        return fail(sy ? EGL_BAD_MATCH : EGL_BAD_PARAMETER);
    gl4a_es.glWaitSync(sy->fence, 0, GL_TIMEOUT_IGNORED);
    return succeed();
}

static EGLBoolean e_GetSyncAttrib(EGLDisplay dpy, EGLSync sync, EGLint attr, EGLAttrib *value)
{
    struct egl_sync *sy = sync;
    if (!sy)
        return fail(EGL_BAD_PARAMETER);
    switch (attr) {
    case EGL_SYNC_TYPE: *value = sy->type; break;
    case EGL_SYNC_CONDITION: *value = EGL_SYNC_PRIOR_COMMANDS_COMPLETE; break;
    case EGL_SYNC_STATUS: {
        GLint st = GL_UNSIGNALED;
        if (gl4a_current)
            gl4a_es.glGetSynciv(sy->fence, GL_SYNC_STATUS, 1, NULL, &st);
        *value = st == GL_SIGNALED ? EGL_SIGNALED : EGL_UNSIGNALED;
        break;
    }
    default:
        return fail(EGL_BAD_ATTRIBUTE);
    }
    return succeed();
}

static EGLImage e_CreateImage(EGLDisplay dpy, EGLContext ctx, EGLenum target, EGLClientBuffer buf,
                              const EGLAttrib *attrs)
{
    fail(EGL_BAD_PARAMETER);
    return EGL_NO_IMAGE;
}

static EGLBoolean e_DestroyImage(EGLDisplay dpy, EGLImage image)
{
    return fail(EGL_BAD_PARAMETER);
}

static EGLSurface e_CreatePbufferFromClientBuffer(EGLDisplay dpy, EGLenum type, EGLClientBuffer b,
                                                  EGLConfig config, const EGLint *attrs)
{
    fail(EGL_BAD_PARAMETER);
    return EGL_NO_SURFACE;
}

static EGLSurface e_CreatePlatformPixmapSurface(EGLDisplay dpy, EGLConfig config, void *pixmap,
                                                const EGLAttrib *attrs)
{
    fail(EGL_BAD_MATCH);
    return EGL_NO_SURFACE;
}

/* ------------------------------------------------------------ devices */

/* EGL_EXT_device_query: one device standing for the system GPU. It has no DRM node
 * (Android does not expose one), so only EGL_EXTENSIONS is answered. Firefox's GPU
 * probe needs these entry points before it accepts an EGL implementation. */
static struct { int unused; } device;
static vendor_t *this_vendor;

static EGLBoolean e_QueryDevicesEXT(EGLint max, EGLDeviceEXT *devices, EGLint *num)
{
    if (!num || (devices && max <= 0))
        return fail(EGL_BAD_PARAMETER);
    if (devices)
        devices[0] = (EGLDeviceEXT)&device;
    *num = 1;
    return succeed();
}

static EGLBoolean e_QueryDisplayAttribEXT(EGLDisplay dpy, EGLint attribute, EGLAttrib *value)
{
    if (!lookup_display(dpy))
        return fail(EGL_BAD_DISPLAY);
    if (attribute != EGL_DEVICE_EXT || !value)
        return fail(EGL_BAD_ATTRIBUTE);
    if (exports && this_vendor)
        exports->setVendorForDevice((EGLDeviceEXT)&device, this_vendor);
    *value = (EGLAttrib)&device;
    return succeed();
}

static const char *e_QueryDeviceStringEXT(EGLDeviceEXT dev, EGLint name)
{
    if (dev != (EGLDeviceEXT)&device) {
        fail(EGL_BAD_DEVICE_EXT);
        return NULL;
    }
    if (name == EGL_EXTENSIONS) {
        succeed();
        return "";
    }
    fail(EGL_BAD_PARAMETER);
    return NULL;
}

static EGLBoolean e_QueryDeviceAttribEXT(EGLDeviceEXT dev, EGLint attribute, EGLAttrib *value)
{
    if (dev != (EGLDeviceEXT)&device)
        return fail(EGL_BAD_DEVICE_EXT);
    return fail(EGL_BAD_ATTRIBUTE);
}

/* glvnd has no built-in dispatch for the per-device functions: it asks the vendors
 * for a stub (getDispatchAddress) and an index (setDispatchIndex), and the stub
 * forwards to the vendor that owns the device. */
static int dispatch_query_device_string = -1, dispatch_query_device_attrib = -1;

static ext_fn device_entry(EGLDeviceEXT dev, int index)
{
    vendor_t *v = exports && index >= 0 ? exports->getVendorFromDevice(dev) : NULL;
    ext_fn fn = v ? exports->fetchDispatchEntry(v, index) : NULL;
    if (!fn && exports)
        exports->setEGLError(EGL_BAD_DEVICE_EXT);
    return fn;
}

static const char *stub_QueryDeviceStringEXT(EGLDeviceEXT dev, EGLint name)
{
    ext_fn fn = device_entry(dev, dispatch_query_device_string);
    return fn ? ((PFNEGLQUERYDEVICESTRINGEXTPROC)fn)(dev, name) : NULL;
}

static EGLBoolean stub_QueryDeviceAttribEXT(EGLDeviceEXT dev, EGLint attribute, EGLAttrib *value)
{
    ext_fn fn = device_entry(dev, dispatch_query_device_attrib);
    return fn ? ((PFNEGLQUERYDEVICEATTRIBEXTPROC)fn)(dev, attribute, value) : EGL_FALSE;
}

/* ------------------------------------------------------------ vendor imports */

void *gl4a_lookup_proc(const char *name);

static const struct {
    const char *name;
    void *fn;
} egl_procs[] = {
    { "eglInitialize", (void *)e_Initialize },
    { "eglGetError", (void *)e_GetError },
    { "eglTerminate", (void *)e_Terminate },
    { "eglQueryString", (void *)e_QueryString },
    { "eglGetConfigs", (void *)e_GetConfigs },
    { "eglChooseConfig", (void *)e_ChooseConfig },
    { "eglGetConfigAttrib", (void *)e_GetConfigAttrib },
    { "eglCreateWindowSurface", (void *)e_CreateWindowSurface },
    { "eglCreatePlatformWindowSurface", (void *)e_CreatePlatformWindowSurface },
    { "eglCreatePlatformWindowSurfaceEXT", (void *)e_CreatePlatformWindowSurface },
    { "eglCreatePbufferSurface", (void *)e_CreatePbufferSurface },
    { "eglCreatePixmapSurface", (void *)e_CreatePixmapSurface },
    { "eglDestroySurface", (void *)e_DestroySurface },
    { "eglQuerySurface", (void *)e_QuerySurface },
    { "eglSurfaceAttrib", (void *)e_SurfaceAttrib },
    { "eglCreateContext", (void *)e_CreateContext },
    { "eglDestroyContext", (void *)e_DestroyContext },
    { "eglMakeCurrent", (void *)e_MakeCurrent },
    { "eglQueryContext", (void *)e_QueryContext },
    { "eglSwapBuffers", (void *)e_SwapBuffers },
    { "eglSwapInterval", (void *)e_SwapInterval },
    { "eglWaitClient", (void *)e_WaitClient },
    { "eglWaitGL", (void *)e_WaitClient },
    { "eglWaitNative", (void *)e_WaitNative },
    { "eglReleaseThread", (void *)e_ReleaseThread },
    { "eglBindTexImage", (void *)e_BindTexImage },
    { "eglReleaseTexImage", (void *)e_ReleaseTexImage },
    { "eglCopyBuffers", (void *)e_CopyBuffers },
    { "eglCreateSync", (void *)e_CreateSync },
    { "eglDestroySync", (void *)e_DestroySync },
    { "eglClientWaitSync", (void *)e_ClientWaitSync },
    { "eglWaitSync", (void *)e_WaitSync },
    { "eglGetSyncAttrib", (void *)e_GetSyncAttrib },
    { "eglCreateImage", (void *)e_CreateImage },
    { "eglDestroyImage", (void *)e_DestroyImage },
    { "eglCreatePbufferFromClientBuffer", (void *)e_CreatePbufferFromClientBuffer },
    { "eglCreatePlatformPixmapSurface", (void *)e_CreatePlatformPixmapSurface },
    { "eglCreatePlatformPixmapSurfaceEXT", (void *)e_CreatePlatformPixmapSurface },
    { "eglQueryDevicesEXT", (void *)e_QueryDevicesEXT },
    { "eglQueryDisplayAttribEXT", (void *)e_QueryDisplayAttribEXT },
    { "eglQueryDisplayAttribKHR", (void *)e_QueryDisplayAttribEXT },
    { "eglQueryDeviceStringEXT", (void *)e_QueryDeviceStringEXT },
    { "eglQueryDeviceAttribEXT", (void *)e_QueryDeviceAttribEXT },
};

static void *get_proc_address(const char *name)
{
    if (!name)
        return NULL;
    if (strncmp(name, "egl", 3) == 0) {
        for (unsigned i = 0; i < GL4A_ARRAY_SIZE(egl_procs); i++)
            if (strcmp(egl_procs[i].name, name) == 0)
                return egl_procs[i].fn;
        GL4A_DEBUG("EGL: no vendor entry point %s", name);
        return NULL;
    }
    return gl4a_lookup_proc(name);
}

static EGLBoolean get_supports_api(EGLenum api)
{
    return api == EGL_OPENGL_API || api == EGL_OPENGL_ES_API;
}

static const char *get_vendor_string(int name)
{
    return name == 0 /* __EGL_VENDOR_STRING_PLATFORM_EXTENSIONS */ ? PLATFORM_EXTS : NULL;
}

static void *get_dispatch_address(const char *name)
{
    if (!strcmp(name, "eglQueryDeviceStringEXT"))
        return (void *)stub_QueryDeviceStringEXT;
    if (!strcmp(name, "eglQueryDeviceAttribEXT"))
        return (void *)stub_QueryDeviceAttribEXT;
    return NULL;
}

static void set_dispatch_index(const char *name, int index)
{
    if (!strcmp(name, "eglQueryDeviceStringEXT"))
        dispatch_query_device_string = index;
    else if (!strcmp(name, "eglQueryDeviceAttribEXT"))
        dispatch_query_device_attrib = index;
}

static EGLenum find_native_display_platform(void *native)
{
#ifdef GL4ALL_HAVE_WAYLAND
    if (gl4a_wl_is_display(native))
        return EGL_PLATFORM_WAYLAND_KHR;
#endif
#ifdef GL4ALL_HAVE_GLX
    return native ? EGL_PLATFORM_X11_KHR : EGL_NONE;
#else
    return EGL_NONE;
#endif
}

EXPORT EGLBoolean __egl_Main(uint32_t version, const struct egl_exports *e, vendor_t *vendor,
                             struct egl_imports *imports)
{
    if ((version >> 16) != 0) {
        GL4A_ERROR("glvnd EGL vendor ABI %u.%u is not supported", version >> 16, version & 0xffff);
        return EGL_FALSE;
    }
    GL4A_DEBUG("EGL: glvnd vendor ABI %u.%u", version >> 16, version & 0xffff);
    exports = e;
    this_vendor = vendor;
    imports->getPlatformDisplay = get_platform_display;
    imports->getSupportsAPI = get_supports_api;
    imports->getVendorString = get_vendor_string;
    imports->getProcAddress = get_proc_address;
    imports->getDispatchAddress = get_dispatch_address;
    imports->setDispatchIndex = set_dispatch_index;
    if ((version & 0xffff) >= 1)
        imports->findNativeDisplayPlatform = find_native_display_platform;
    return EGL_TRUE;
}
