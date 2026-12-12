/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* GLX 1.4 window-system binding for GL4ALL (X11, e.g. termux-x11).
 *
 * Rendering always happens in GL4ALL surfaces (driver FBOs); glXSwapBuffers
 * reads the frame back and pushes it to the X drawable. */
#include "gl4a_internal.h"
#include "glx_defs.h"
#include "present_x11.h"
#include "presenter.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#define EXPORT __attribute__((visibility("default")))

void *gl4a_lookup_proc(const char *name);

struct gl4a_glx_config {
    int id;
    int screen;
    bool double_buffer, alpha, depth, stencil, srgb;
    int samples;
    VisualID visualid;
    int visual_depth;
    int visual_class;
};

struct gl4a_glx_context {
    struct gl4a_context *ctx;
    struct gl4a_glx_config *config;
    Display *dpy;
    GLXDrawable draw, read;
    int render_type;
    XID id;
    bool destroyed; /* glXDestroyContext while current: freed once released */
};

enum drawable_kind { DRAWABLE_WINDOW, DRAWABLE_PIXMAP, DRAWABLE_PBUFFER };

struct gl4a_glx_drawable {
    XID xid;              /* GLX drawable id */
    Drawable x_drawable;  /* underlying X window/pixmap (0 for pbuffers) */
    Display *dpy;
    enum drawable_kind kind;
    struct gl4a_glx_config *config;
    struct gl4a_surface *surface;
    struct gl4a_x11_present present;
    bool present_ready;
    struct gl4a_presenter *presenter; /* asynchronous presentation thread */
    bool presenter_failed;
    int swap_interval;
    struct timespec last_swap;
    bool explicit_glx; /* created by glXCreateWindow/Pixmap/Pbuffer */
};

static pthread_mutex_t glx_lock = PTHREAD_MUTEX_INITIALIZER;
static struct gl4a_map drawables; /* xid -> gl4a_glx_drawable */
static struct gl4a_glx_config *configs;
static int num_configs;
static Display *configs_dpy;
static XID next_pbuffer_id = 0x7f000001;
static __thread struct gl4a_glx_context *current_glx;
static __thread Display *current_dpy;
static int default_swap_interval = -1;

/* ------------------------------------------------------------ configs */

static void init_configs(Display *dpy, int screen)
{
    if (configs && configs_dpy == dpy)
        return;
    free(configs);
    Visual *vis = DefaultVisual(dpy, screen);
    int vdepth = DefaultDepth(dpy, screen);
    static const int sample_counts[] = { 0, 4 };
    int n = 0;
    configs = calloc(2 * 2 * 2 * 2 * 2 * 2, sizeof(*configs));
    for (int db = 1; db >= 0; db--)
        for (int a = 1; a >= 0; a--)
            for (int d = 1; d >= 0; d--)
                for (int st = 1; st >= 0; st--)
                    for (int ms = 0; ms < 2; ms++)
                        for (int srgb = 0; srgb < 2; srgb++) {
                            struct gl4a_glx_config *c = &configs[n];
                            c->id = n + 1;
                            c->screen = screen;
                            c->double_buffer = db;
                            c->alpha = a;
                            c->depth = d;
                            c->stencil = st;
                            c->samples = sample_counts[ms];
                            c->srgb = srgb;
                            c->visualid = XVisualIDFromVisual(vis);
                            c->visual_depth = vdepth;
                            c->visual_class = vis->class;
                            n++;
                        }
    num_configs = n;
    configs_dpy = dpy;
}

static int config_attrib(const struct gl4a_glx_config *c, int attrib, int *value)
{
    switch (attrib) {
    case GLX_USE_GL: *value = True; break;
    case GLX_BUFFER_SIZE: *value = c->alpha ? 32 : 24; break;
    case GLX_LEVEL: *value = 0; break;
    case GLX_RGBA: *value = True; break;
    case GLX_DOUBLEBUFFER: *value = c->double_buffer; break;
    case GLX_STEREO: *value = False; break;
    case GLX_AUX_BUFFERS: *value = 0; break;
    case GLX_RED_SIZE: case GLX_GREEN_SIZE: case GLX_BLUE_SIZE: *value = 8; break;
    case GLX_ALPHA_SIZE: *value = c->alpha ? 8 : 0; break;
    case GLX_DEPTH_SIZE: *value = c->depth ? 24 : 0; break;
    case GLX_STENCIL_SIZE: *value = c->stencil ? 8 : 0; break;
    case GLX_ACCUM_RED_SIZE: case GLX_ACCUM_GREEN_SIZE: case GLX_ACCUM_BLUE_SIZE:
    case GLX_ACCUM_ALPHA_SIZE: *value = 0; break;
    case GLX_CONFIG_CAVEAT: *value = GLX_NONE; break;
    case GLX_X_VISUAL_TYPE:
        *value = c->visual_class == TrueColor ? GLX_TRUE_COLOR : GLX_DIRECT_COLOR;
        break;
    case GLX_TRANSPARENT_TYPE: *value = GLX_NONE; break;
    case GLX_TRANSPARENT_INDEX_VALUE: case GLX_TRANSPARENT_RED_VALUE:
    case GLX_TRANSPARENT_GREEN_VALUE: case GLX_TRANSPARENT_BLUE_VALUE:
    case GLX_TRANSPARENT_ALPHA_VALUE: *value = 0; break;
    case GLX_VISUAL_ID: *value = (int)c->visualid; break;
    case GLX_SCREEN: *value = c->screen; break;
    case GLX_DRAWABLE_TYPE: *value = GLX_WINDOW_BIT | GLX_PIXMAP_BIT | GLX_PBUFFER_BIT; break;
    case GLX_RENDER_TYPE: *value = GLX_RGBA_BIT; break;
    case GLX_X_RENDERABLE: *value = True; break;
    case GLX_FBCONFIG_ID: *value = c->id; break;
    case GLX_MAX_PBUFFER_WIDTH: case GLX_MAX_PBUFFER_HEIGHT:
        *value = gl4a_caps.max_texture_size ? gl4a_caps.max_texture_size : 4096;
        break;
    case GLX_MAX_PBUFFER_PIXELS: *value = 4096 * 4096; break;
    case GLX_SAMPLE_BUFFERS: *value = c->samples ? 1 : 0; break;
    case GLX_SAMPLES: *value = c->samples; break;
    case GLX_FRAMEBUFFER_SRGB_CAPABLE_ARB: *value = c->srgb; break;
    default:
        return GLX_BAD_ATTRIBUTE;
    }
    return Success;
}

struct match {
    int attrib, value;
};

/* Parses a GLX attribute list. Legacy lists (glXChooseVisual) have boolean
 * attributes without values. */
static int parse_attribs(const int *attribs, bool legacy, struct match *out, int max)
{
    int n = 0;
    bool rgba_seen = false;
    for (int i = 0; attribs && attribs[i] != None && n < max; i++) {
        int a = attribs[i];
        if (legacy && (a == GLX_RGBA || a == GLX_DOUBLEBUFFER || a == GLX_STEREO ||
                       a == GLX_USE_GL)) {
            if (a == GLX_RGBA)
                rgba_seen = true;
            out[n].attrib = a;
            out[n].value = True;
            n++;
            continue;
        }
        out[n].attrib = a;
        out[n].value = attribs[++i];
        n++;
    }
    if (legacy && !rgba_seen && n < max) {
        out[n].attrib = GLX_RGBA;
        out[n].value = False; /* color index: unsupported, will not match */
        n++;
    }
    return n;
}

static bool config_matches(const struct gl4a_glx_config *c, const struct match *m, int n,
                           bool legacy)
{
    /* GLX_DOUBLEBUFFER defaults to "don't care" for FBConfigs and to single
     * buffering for legacy visuals. */
    unsigned db_req = legacy ? 0 : GLX_DONT_CARE;
    for (int i = 0; i < n; i++) {
        int v;
        int a = m[i].attrib, want = m[i].value;
        if (a == GLX_DOUBLEBUFFER) {
            db_req = legacy ? 1 : (unsigned)want;
            continue;
        }
        if ((unsigned)want == GLX_DONT_CARE)
            continue;
        if (config_attrib(c, a, &v) != Success)
            continue; /* unknown attributes are ignored */
        switch (a) {
        case GLX_BUFFER_SIZE: case GLX_RED_SIZE: case GLX_GREEN_SIZE: case GLX_BLUE_SIZE:
        case GLX_ALPHA_SIZE: case GLX_DEPTH_SIZE: case GLX_STENCIL_SIZE: case GLX_AUX_BUFFERS:
        case GLX_ACCUM_RED_SIZE: case GLX_ACCUM_GREEN_SIZE: case GLX_ACCUM_BLUE_SIZE:
        case GLX_ACCUM_ALPHA_SIZE: case GLX_SAMPLE_BUFFERS: case GLX_SAMPLES:
            if (v < want)
                return false;
            break;
        case GLX_DRAWABLE_TYPE: case GLX_RENDER_TYPE:
            if ((v & want) != want)
                return false;
            break;
        case GLX_RGBA:
            if (legacy && !want)
                return false;
            break;
        case GLX_FRAMEBUFFER_SRGB_CAPABLE_ARB:
            if (want && !v)
                return false;
            break;
        case GLX_CONFIG_CAVEAT: case GLX_X_VISUAL_TYPE: case GLX_TRANSPARENT_TYPE:
        case GLX_LEVEL: case GLX_STEREO: case GLX_FBCONFIG_ID: case GLX_VISUAL_ID:
        case GLX_X_RENDERABLE:
            if (v != want)
                return false;
            break;
        }
    }
    if (db_req != GLX_DONT_CARE && c->double_buffer != (db_req != 0))
        return false;
    return true;
}

static int requested(const struct match *m, int n, int attrib)
{
    for (int i = 0; i < n; i++)
        if (m[i].attrib == attrib && (unsigned)m[i].value != GLX_DONT_CARE)
            return m[i].value;
    return 0;
}

static const struct match *sort_m;
static int sort_n;
static int cmp_configs(const void *pa, const void *pb)
{
    const struct gl4a_glx_config *a = *(const struct gl4a_glx_config *const *)pa;
    const struct gl4a_glx_config *b = *(const struct gl4a_glx_config *const *)pb;
    /* larger requested color (alpha) first, then smaller buffers, then the rest */
    if (requested(sort_m, sort_n, GLX_ALPHA_SIZE) && a->alpha != b->alpha)
        return b->alpha - a->alpha;
    if (a->alpha != b->alpha)
        return a->alpha - b->alpha;
    if (a->srgb != b->srgb)
        return a->srgb - b->srgb;
    if (a->samples != b->samples)
        return a->samples - b->samples;
    if (a->depth != b->depth)
        return requested(sort_m, sort_n, GLX_DEPTH_SIZE) ? b->depth - a->depth
                                                         : a->depth - b->depth;
    if (a->stencil != b->stencil)
        return a->stencil - b->stencil;
    /* single-buffered first when the app does not care (GLX 1.4 table 3.4, as Mesa):
     * freeglut's GLUT_SINGLE asks for no GLX_DOUBLEBUFFER and only calls glFlush */
    if (a->double_buffer != b->double_buffer)
        return a->double_buffer - b->double_buffer;
    return a->id - b->id;
}

static struct gl4a_glx_config **choose(Display *dpy, int screen, const int *attribs,
                                       bool legacy, int *nelements)
{
    init_configs(dpy, screen);
    struct match m[128];
    int n = parse_attribs(attribs, legacy, m, 128);
    int fbid = requested(m, n, GLX_FBCONFIG_ID);
    struct gl4a_glx_config **out = malloc(sizeof(*out) * num_configs);
    int k = 0;
    for (int i = 0; i < num_configs; i++) {
        if (fbid && configs[i].id != fbid)
            continue;
        if (!fbid && !config_matches(&configs[i], m, n, legacy))
            continue;
        out[k++] = &configs[i];
    }
    sort_m = m;
    sort_n = n;
    qsort(out, k, sizeof(*out), cmp_configs);
    *nelements = k;
    if (!k) {
        free(out);
        return NULL;
    }
    return out;
}

static XVisualInfo *visual_for(Display *dpy, const struct gl4a_glx_config *c)
{
    XVisualInfo tmpl;
    tmpl.visualid = c->visualid;
    tmpl.screen = c->screen;
    int n = 0;
    return XGetVisualInfo(dpy, VisualIDMask | VisualScreenMask, &tmpl, &n);
}

/* Best config for a visual (legacy entry points pass visuals, not configs). */
static struct gl4a_glx_config *config_for_visual(Display *dpy, XVisualInfo *vis)
{
    init_configs(dpy, vis ? vis->screen : DefaultScreen(dpy));
    if (vis && vis->visualid >= 0x100000 && (int)(vis->visualid - 0x100000) < num_configs)
        return &configs[vis->visualid - 0x100000];
    return &configs[0]; /* double-buffered, alpha, depth, stencil */
}

EXPORT GLXFBConfig *glXChooseFBConfig(Display *dpy, int screen, const int *attribList,
                                      int *nitems)
{
    if (!gl4a_driver_init()) {
        *nitems = 0;
        return NULL;
    }
    GLXFBConfig *r = (GLXFBConfig *)choose(dpy, screen, attribList, false, nitems);
    if (gl4a_log_level >= GL4A_LOG_DEBUG) {
        char buf[512];
        int len = 0;
        for (int i = 0; attribList && attribList[i] != None && len < 480; i += 2)
            len += snprintf(buf + len, sizeof(buf) - len, " 0x%x=%d", attribList[i],
                            attribList[i + 1]);
        buf[len] = 0;
        GL4A_DEBUG("GLX: ChooseFBConfig(%s) -> %d configs", buf, *nitems);
    }
    return r;
}

EXPORT GLXFBConfig *glXGetFBConfigs(Display *dpy, int screen, int *nelements)
{
    init_configs(dpy, screen);
    GLXFBConfig *out = malloc(sizeof(*out) * num_configs);
    for (int i = 0; i < num_configs; i++)
        out[i] = &configs[i];
    *nelements = num_configs;
    return out;
}

EXPORT int glXGetFBConfigAttrib(Display *dpy, GLXFBConfig config, int attribute, int *value)
{
    if (!config)
        return GLX_BAD_ATTRIBUTE;
    return config_attrib(config, attribute, value);
}

EXPORT XVisualInfo *glXGetVisualFromFBConfig(Display *dpy, GLXFBConfig config)
{
    return config ? visual_for(dpy, config) : NULL;
}

EXPORT XVisualInfo *glXChooseVisual(Display *dpy, int screen, int *attribList)
{
    if (!gl4a_driver_init())
        return NULL;
    int n = 0;
    struct gl4a_glx_config **c = choose(dpy, screen, attribList, true, &n);
    if (!c)
        return NULL;
    XVisualInfo *v = visual_for(dpy, c[0]);
    free(c);
    return v;
}

EXPORT int glXGetConfig(Display *dpy, XVisualInfo *visual, int attrib, int *value)
{
    struct gl4a_glx_config *c = config_for_visual(dpy, visual);
    return config_attrib(c, attrib, value) == Success ? 0 : GLX_BAD_ATTRIBUTE;
}

/* ------------------------------------------------------------ drawables */

static void drawable_present(struct gl4a_surface *s, struct gl4a_context *ctx)
{
    struct gl4a_glx_drawable *d = s->user;
    if (!d || d->kind == DRAWABLE_PBUFFER)
        return;
    static int finish = -1;
    if (finish < 0)
        finish = gl4a_env_bool("GL4ALL_PROFILE_FINISH", false);
    if (finish) {
        /* profiling: how long the application's frame takes on the GPU */
        static double sum;
        static unsigned n;
        struct timespec a, b;
        clock_gettime(CLOCK_MONOTONIC, &a);
        gl4a_es.glFinish();
        clock_gettime(CLOCK_MONOTONIC, &b);
        sum += (b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6;
        if (++n == 30) {
            GL4A_INFO("frames: glFinish before presenting took %.2f ms", sum / n);
            sum = 0;
            n = 0;
        }
    }
    if (d->kind == DRAWABLE_WINDOW && !d->presenter_failed) {
        static int async = -1;
        if (async < 0)
            async = gl4a_env_bool("GL4ALL_ASYNC_PRESENT", true);
        if (async && !d->presenter)
            d->presenter = gl4a_presenter_create(DisplayString(d->dpy), (uint32_t)d->x_drawable);
        if (!async || !d->presenter)
            d->presenter_failed = true;
        else if (gl4a_presenter_submit(d->presenter, ctx, s, d->swap_interval > 0 || !s->double_buffered))
            return;
    }
    if (!d->present_ready) {
        XWindowAttributes wa;
        Visual *vis = DefaultVisual(d->dpy, DefaultScreen(d->dpy));
        int depth = DefaultDepth(d->dpy, DefaultScreen(d->dpy));
        if (d->kind == DRAWABLE_WINDOW && XGetWindowAttributes(d->dpy, d->x_drawable, &wa)) {
            vis = wa.visual;
            depth = wa.depth;
        }
        gl4a_x11_present_init(&d->present, d->dpy, d->x_drawable, vis, depth);
        d->present_ready = true;
    }
    gl4a_x11_present_frame(&d->present, ctx, s);
}

static void drawable_destroy_user(struct gl4a_surface *s)
{
    struct gl4a_glx_drawable *d = s->user;
    if (!d)
        return;
    gl4a_presenter_destroy(d->presenter);
    if (d->present_ready)
        gl4a_x11_present_fini(&d->present);
    free(d);
}

static bool query_size(Display *dpy, Drawable dr, int *w, int *h)
{
    Window root;
    int x, y;
    unsigned uw, uh, bw, depth;
    if (!XGetGeometry(dpy, dr, &root, &x, &y, &uw, &uh, &bw, &depth))
        return false;
    *w = (int)uw;
    *h = (int)uh;
    return true;
}

static struct gl4a_glx_drawable *drawable_get(GLXDrawable xid)
{
    pthread_mutex_lock(&glx_lock);
    struct gl4a_glx_drawable *d = gl4a_map_get(&drawables, (uint32_t)xid);
    pthread_mutex_unlock(&glx_lock);
    return d;
}

static struct gl4a_glx_drawable *drawable_create(Display *dpy, XID xid, Drawable x_drawable,
                                                 enum drawable_kind kind,
                                                 struct gl4a_glx_config *cfg, int w, int h)
{
    struct gl4a_glx_drawable *d = calloc(1, sizeof(*d));
    d->xid = xid;
    d->x_drawable = x_drawable;
    d->dpy = dpy;
    d->kind = kind;
    d->config = cfg;
    if (default_swap_interval < 0)
        default_swap_interval = gl4a_default_swap_interval();
    d->swap_interval = default_swap_interval;
    if (x_drawable && (w <= 0 || h <= 0))
        query_size(dpy, x_drawable, &w, &h);
    d->surface = gl4a_surface_create(w, h, cfg->samples, cfg->alpha, cfg->depth, cfg->stencil,
                                     kind == DRAWABLE_WINDOW ? cfg->double_buffer : false);
    d->surface->srgb = cfg->srgb;
    d->surface->user = d;
    d->surface->present = drawable_present;
    d->surface->destroy_user = drawable_destroy_user;
    pthread_mutex_lock(&glx_lock);
    gl4a_map_put(&drawables, (uint32_t)xid, d);
    pthread_mutex_unlock(&glx_lock);
    return d;
}

/* Implicit drawables: plain X windows passed to glXMakeCurrent. */
static struct gl4a_glx_drawable *drawable_for(Display *dpy, GLXDrawable xid,
                                              struct gl4a_glx_config *cfg)
{
    if (!xid)
        return NULL;
    struct gl4a_glx_drawable *d = drawable_get(xid);
    if (d)
        return d;
    return drawable_create(dpy, xid, xid, DRAWABLE_WINDOW, cfg, 0, 0);
}

static void drawable_release(struct gl4a_glx_drawable *d)
{
    pthread_mutex_lock(&glx_lock);
    gl4a_map_remove(&drawables, (uint32_t)d->xid);
    pthread_mutex_unlock(&glx_lock);
    struct gl4a_surface *s = d->surface;
    /* the surface (and d, via destroy_user) dies with its last reference */
    gl4a_surface_unref(s);
}

static void refresh_size(struct gl4a_glx_drawable *d)
{
    if (!d || d->kind == DRAWABLE_PBUFFER)
        return;
    int w, h;
    if (query_size(d->dpy, d->x_drawable, &w, &h) &&
        (w != d->surface->width || h != d->surface->height)) {
        GL4A_DEBUG("drawable 0x%lx resized to %dx%d", (unsigned long)d->xid, w, h);
        gl4a_surface_resize(d->surface, w, h);
    }
}

EXPORT GLXWindow glXCreateWindow(Display *dpy, GLXFBConfig config, Window win,
                                 const int *attribList)
{
    if (!config)
        return None;
    struct gl4a_glx_drawable *d = drawable_get(win);
    if (d)
        return win;
    d = drawable_create(dpy, win, win, DRAWABLE_WINDOW, config, 0, 0);
    d->explicit_glx = true;
    return win;
}

EXPORT void glXDestroyWindow(Display *dpy, GLXWindow window)
{
    struct gl4a_glx_drawable *d = drawable_get(window);
    if (d)
        drawable_release(d);
}

EXPORT GLXPixmap glXCreatePixmap(Display *dpy, GLXFBConfig config, Pixmap pixmap,
                                 const int *attribList)
{
    if (!config)
        return None;
    struct gl4a_glx_drawable *d =
        drawable_create(dpy, pixmap, pixmap, DRAWABLE_PIXMAP, config, 0, 0);
    d->explicit_glx = true;
    return pixmap;
}

EXPORT void glXDestroyPixmap(Display *dpy, GLXPixmap pixmap)
{
    struct gl4a_glx_drawable *d = drawable_get(pixmap);
    if (d)
        drawable_release(d);
}

EXPORT GLXPixmap glXCreateGLXPixmap(Display *dpy, XVisualInfo *visual, Pixmap pixmap)
{
    struct gl4a_glx_config *c = config_for_visual(dpy, visual);
    return glXCreatePixmap(dpy, c, pixmap, NULL);
}

EXPORT void glXDestroyGLXPixmap(Display *dpy, GLXPixmap pixmap)
{
    glXDestroyPixmap(dpy, pixmap);
}

EXPORT GLXPbuffer glXCreatePbuffer(Display *dpy, GLXFBConfig config, const int *attribList)
{
    if (!config)
        return None;
    int w = 0, h = 0;
    for (int i = 0; attribList && attribList[i] != None; i += 2) {
        if (attribList[i] == GLX_PBUFFER_WIDTH)
            w = attribList[i + 1];
        else if (attribList[i] == GLX_PBUFFER_HEIGHT)
            h = attribList[i + 1];
    }
    pthread_mutex_lock(&glx_lock);
    XID id = next_pbuffer_id++;
    pthread_mutex_unlock(&glx_lock);
    struct gl4a_glx_drawable *d =
        drawable_create(dpy, id, 0, DRAWABLE_PBUFFER, config, w > 0 ? w : 1, h > 0 ? h : 1);
    d->explicit_glx = true;
    return id;
}

EXPORT void glXDestroyPbuffer(Display *dpy, GLXPbuffer pbuf)
{
    struct gl4a_glx_drawable *d = drawable_get(pbuf);
    if (d)
        drawable_release(d);
}

EXPORT void glXQueryDrawable(Display *dpy, GLXDrawable draw, int attribute, unsigned int *value)
{
    struct gl4a_glx_drawable *d = drawable_get(draw);
    if (!d) {
        *value = 0;
        return;
    }
    switch (attribute) {
    case GLX_WIDTH: *value = d->surface->width; break;
    case GLX_HEIGHT: *value = d->surface->height; break;
    case GLX_PRESERVED_CONTENTS: *value = True; break;
    case GLX_LARGEST_PBUFFER: *value = False; break;
    case GLX_FBCONFIG_ID: *value = d->config->id; break;
    case GLX_SWAP_INTERVAL_EXT: *value = d->swap_interval; break;
    case GLX_MAX_SWAP_INTERVAL_EXT: *value = 8; break;
    default: *value = 0; break;
    }
}

EXPORT void glXSelectEvent(Display *dpy, GLXDrawable draw, unsigned long event_mask) {}

EXPORT void glXGetSelectedEvent(Display *dpy, GLXDrawable draw, unsigned long *event_mask)
{
    *event_mask = 0;
}

/* ------------------------------------------------------------ contexts */

static GLXContext create_context(Display *dpy, struct gl4a_glx_config *config,
                                 GLXContext share, int major, int minor, int flags, int profile)
{
    GL4A_DEBUG("GLX: context request %d.%d flags 0x%x profile 0x%x", major, minor, flags,
               profile);
    if (!gl4a_driver_init())
        return NULL;
    if (!config) {
        init_configs(dpy, DefaultScreen(dpy));
        config = &configs[0];
    }
    if (profile & GLX_CONTEXT_ES2_PROFILE_BIT_EXT) {
        /* OpenGL ES 2.0 - 3.x: the driver's own API (see es_profile.c) */
        if (major < 2 || major * 10 + minor > gl4a_caps.es_major * 10 + gl4a_caps.es_minor) {
            GL4A_WARN("app requested OpenGL ES %d.%d; this device supports ES %d.%d", major, minor,
                      gl4a_caps.es_major, gl4a_caps.es_minor);
            return NULL;
        }
    } else if ((profile & GLX_CONTEXT_COMPATIBILITY_PROFILE_BIT_ARB) &&
               (major > 3 || (major == 3 && minor >= 2)) &&
               gl4a_env_bool("GL4ALL_STRICT_PROFILE", false)) {
        return NULL;
    }
    /* Legacy requests (glXCreateContext, versions below 3.2) and compatibility-profile
     * ones get a compatibility context (src/compat) of the highest version, others a
     * core context. GL4ALL_COMPAT=0 gives every request a core context. */
    bool es = profile & GLX_CONTEXT_ES2_PROFILE_BIT_EXT;
    bool compat = !es && !(flags & GL_CONTEXT_FLAG_FORWARD_COMPATIBLE_BIT) &&
                  ((profile & GLX_CONTEXT_COMPATIBILITY_PROFILE_BIT_ARB) ||
                   major * 10 + minor < 32) &&
                  gl4a_env_bool("GL4ALL_COMPAT", true);
    int want = es ? 10 : major * 10 + minor;
    int have = gl4a_caps.gl_major * 10 + gl4a_caps.gl_minor;
    if (want > have) {
        GL4A_WARN("app requested OpenGL %d.%d; this device supports %d.%d", major, minor,
                  gl4a_caps.gl_major, gl4a_caps.gl_minor);
        return NULL;
    }
    struct gl4a_context *ctx = gl4a_context_create(
        gl4a_caps.gl_major, gl4a_caps.gl_minor, flags,
        compat ? GL_CONTEXT_COMPATIBILITY_PROFILE_BIT : GL_CONTEXT_CORE_PROFILE_BIT,
        share ? share->ctx : NULL);
    if (!ctx)
        return NULL;
    ctx->es_api = es;
    struct gl4a_glx_context *g = calloc(1, sizeof(*g));
    g->ctx = ctx;
    g->config = config;
    g->dpy = dpy;
    g->render_type = GLX_RGBA_TYPE;
    static XID next_ctx_id = 1;
    g->id = next_ctx_id++;
    return g;
}

EXPORT GLXContext glXCreateContext(Display *dpy, XVisualInfo *vis, GLXContext shareList,
                                   Bool direct)
{
    return create_context(dpy, config_for_visual(dpy, vis), shareList, 1, 0, 0, 0);
}

EXPORT GLXContext glXCreateNewContext(Display *dpy, GLXFBConfig config, int renderType,
                                      GLXContext shareList, Bool direct)
{
    return create_context(dpy, config, shareList, 1, 0, 0, 0);
}

EXPORT GLXContext glXCreateContextAttribsARB(Display *dpy, GLXFBConfig config,
                                             GLXContext share_context, Bool direct,
                                             const int *attrib_list)
{
    int major = 1, minor = 0, flags = 0, profile = GLX_CONTEXT_CORE_PROFILE_BIT_ARB;
    for (int i = 0; attrib_list && attrib_list[i] != None; i += 2) {
        switch (attrib_list[i]) {
        case GLX_CONTEXT_MAJOR_VERSION_ARB: major = attrib_list[i + 1]; break;
        case GLX_CONTEXT_MINOR_VERSION_ARB: minor = attrib_list[i + 1]; break;
        case GLX_CONTEXT_FLAGS_ARB: flags = attrib_list[i + 1]; break;
        case GLX_CONTEXT_PROFILE_MASK_ARB: profile = attrib_list[i + 1]; break;
        }
    }
    int gl_flags = 0;
    if (flags & GLX_CONTEXT_DEBUG_BIT_ARB)
        gl_flags |= GL_CONTEXT_FLAG_DEBUG_BIT;
    if (flags & GLX_CONTEXT_FORWARD_COMPATIBLE_BIT_ARB)
        gl_flags |= GL_CONTEXT_FLAG_FORWARD_COMPATIBLE_BIT;
    if (flags & GLX_CONTEXT_ROBUST_ACCESS_BIT_ARB)
        gl_flags |= GL_CONTEXT_FLAG_ROBUST_ACCESS_BIT;
    return create_context(dpy, config, share_context, major, minor, gl_flags, profile);
}

EXPORT void glXDestroyContext(Display *dpy, GLXContext ctx)
{
    if (!ctx)
        return;
    if (current_glx == ctx) {
        /* GLX 1.4 3.3.7: destruction waits until the context is no longer current */
        ctx->destroyed = true;
        return;
    }
    gl4a_context_destroy(ctx->ctx);
    free(ctx);
}

/* After the thread's current context changed: free the old one if it was deleted. */
static void release_old_context(GLXContext old)
{
    if (old && old != current_glx && old->destroyed) {
        gl4a_context_destroy(old->ctx);
        free(old);
    }
}

EXPORT Bool glXMakeContextCurrent(Display *dpy, GLXDrawable draw, GLXDrawable read,
                                  GLXContext ctx)
{
    GLXContext old = current_glx;
    if (!ctx) {
        gl4a_make_current(NULL, NULL, NULL);
        current_glx = NULL;
        current_dpy = NULL;
        release_old_context(old);
        return True;
    }
    struct gl4a_glx_drawable *dd = drawable_for(dpy, draw, ctx->config);
    struct gl4a_glx_drawable *rd = read == draw ? dd : drawable_for(dpy, read, ctx->config);
    refresh_size(dd);
    if (rd != dd)
        refresh_size(rd);
    if (!gl4a_make_current(ctx->ctx, dd ? dd->surface : NULL, rd ? rd->surface : NULL)) {
        GL4A_DEBUG("GLX: make current of 0x%lx failed", (unsigned long)draw);
        return False;
    }
    ctx->draw = draw;
    ctx->read = read;
    current_glx = ctx;
    current_dpy = dpy;
    release_old_context(old);
    return True;
}

EXPORT Bool glXMakeCurrent(Display *dpy, GLXDrawable drawable, GLXContext ctx)
{
    return glXMakeContextCurrent(dpy, drawable, drawable, ctx);
}

EXPORT GLXContext glXGetCurrentContext(void)
{
    return current_glx;
}

EXPORT GLXDrawable glXGetCurrentDrawable(void)
{
    return current_glx ? current_glx->draw : None;
}

EXPORT GLXDrawable glXGetCurrentReadDrawable(void)
{
    return current_glx ? current_glx->read : None;
}

EXPORT Display *glXGetCurrentDisplay(void)
{
    return current_glx ? current_dpy : NULL;
}

EXPORT Bool glXIsDirect(Display *dpy, GLXContext ctx)
{
    return True;
}

EXPORT void glXCopyContext(Display *dpy, GLXContext src, GLXContext dst, unsigned long mask) {}

EXPORT int glXQueryContext(Display *dpy, GLXContext ctx, int attribute, int *value)
{
    if (!ctx)
        return GLX_BAD_CONTEXT;
    switch (attribute) {
    case GLX_FBCONFIG_ID: *value = ctx->config->id; return Success;
    case GLX_RENDER_TYPE: *value = ctx->render_type; return Success;
    case GLX_SCREEN: *value = ctx->config->screen; return Success;
    }
    return GLX_BAD_ATTRIBUTE;
}

EXPORT GLXContextID glXGetContextIDEXT(const GLXContext ctx)
{
    return ctx ? ctx->id : None;
}

/* ------------------------------------------------------------ swapping */

static void pace(struct gl4a_glx_drawable *d)
{
    if (d->swap_interval <= 0)
        return;
    static double frame_ns = 0;
    if (frame_ns == 0) {
        const char *hz = gl4a_getenv("GL4ALL_REFRESH_RATE");
        frame_ns = 1e9 / (hz ? atof(hz) : 60.0);
    }
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    double last = d->last_swap.tv_sec * 1e9 + d->last_swap.tv_nsec;
    double cur = now.tv_sec * 1e9 + now.tv_nsec;
    double target = last + frame_ns * d->swap_interval;
    if (last > 0 && cur < target) {
        struct timespec ts = { (time_t)(target / 1e9), (long)((long long)target % 1000000000LL) };
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL);
        cur = target;
    } else if (last > 0 && cur - target > frame_ns) {
        target = cur; /* fell behind: don't try to catch up */
    }
    double next = last > 0 && cur <= target + 1 ? target : cur;
    d->last_swap.tv_sec = (time_t)(next / 1e9);
    d->last_swap.tv_nsec = (long)((long long)next % 1000000000LL);
}

EXPORT void glXSwapBuffers(Display *dpy, GLXDrawable drawable)
{
    struct gl4a_glx_drawable *d = drawable_get(drawable);
    struct gl4a_context *ctx = gl4a_current;
    if (!d || !ctx || d->kind != DRAWABLE_WINDOW)
        return;
    if (ctx->draw_surface != d->surface && ctx->read_surface != d->surface) {
        GL4A_DEBUG("glXSwapBuffers on a drawable not current to this thread");
        return;
    }
    gl4a_es.glFlush();
    pace(d);
    drawable_present(d->surface, ctx);
    gl4a_surface_throttle(d->surface);
    refresh_size(d);
    if (ctx->draw_surface == d->surface || ctx->read_surface == d->surface)
        gl4a_bind_default_fbos(ctx);
}

EXPORT void glXWaitGL(void)
{
    if (!gl4a_current)
        return;
    gl4a_es.glFinish();
    /* frames handed to the presenter are part of the GL work to wait for */
    struct gl4a_glx_drawable *d = current_glx ? drawable_get(current_glx->draw) : NULL;
    if (d && d->presenter)
        gl4a_presenter_wait_idle(d->presenter);
}

EXPORT void glXWaitX(void)
{
    if (current_dpy)
        XSync(current_dpy, False);
}

EXPORT void glXUseXFont(Font font, int first, int count, int listBase)
{
    GL4A_WARN_ONCE("glXUseXFont needs display lists (compatibility profile); ignored");
}

static struct gl4a_glx_drawable *current_draw_drawable(void)
{
    if (!current_glx)
        return NULL;
    return drawable_get(current_glx->draw);
}

EXPORT void glXSwapIntervalEXT(Display *dpy, GLXDrawable drawable, int interval)
{
    struct gl4a_glx_drawable *d = drawable_get(drawable);
    if (d)
        d->swap_interval = gl4a_app_swap_interval(interval < 0 ? -interval : interval);
}

EXPORT int glXSwapIntervalMESA(unsigned int interval)
{
    struct gl4a_glx_drawable *d = current_draw_drawable();
    if (!d)
        return GLX_BAD_CONTEXT;
    d->swap_interval = gl4a_app_swap_interval((int)interval);
    return 0;
}

EXPORT int glXGetSwapIntervalMESA(void)
{
    struct gl4a_glx_drawable *d = current_draw_drawable();
    return d ? d->swap_interval : 0;
}

EXPORT int glXSwapIntervalSGI(int interval)
{
    if (interval <= 0)
        return GLX_BAD_VALUE;
    return glXSwapIntervalMESA((unsigned)interval);
}

/* ------------------------------------------------------------ queries */

static const char glx_extensions[] =
    "GLX_ARB_create_context GLX_ARB_create_context_profile GLX_ARB_create_context_robustness "
    "GLX_EXT_create_context_es2_profile GLX_EXT_create_context_es_profile "
    "GLX_ARB_framebuffer_sRGB GLX_ARB_get_proc_address GLX_ARB_multisample "
    "GLX_EXT_framebuffer_sRGB GLX_EXT_import_context GLX_EXT_swap_control "
    "GLX_EXT_visual_info GLX_EXT_visual_rating GLX_MESA_query_renderer GLX_MESA_swap_control "
    "GLX_SGI_swap_control GLX_SGIX_fbconfig GLX_SGIX_pbuffer";

EXPORT Bool glXQueryExtension(Display *dpy, int *errorBase, int *eventBase)
{
    if (errorBase)
        *errorBase = 0;
    if (eventBase)
        *eventBase = 0;
    return True;
}

EXPORT Bool glXQueryVersion(Display *dpy, int *major, int *minor)
{
    if (major)
        *major = 1;
    if (minor)
        *minor = 4;
    return True;
}

EXPORT const char *glXQueryExtensionsString(Display *dpy, int screen)
{
    return glx_extensions;
}

EXPORT const char *glXGetClientString(Display *dpy, int name)
{
    switch (name) {
    case GLX_VENDOR: return "GL4ALL";
    case GLX_VERSION: return "1.4";
    case GLX_EXTENSIONS: return glx_extensions;
    }
    return NULL;
}

EXPORT const char *glXQueryServerString(Display *dpy, int screen, int name)
{
    return glXGetClientString(dpy, name);
}

EXPORT Bool glXQueryCurrentRendererIntegerMESA(int attribute, unsigned int *value)
{
    if (!gl4a_driver_init())
        return False;
    switch (attribute) {
    case GLX_RENDERER_VENDOR_ID_MESA: value[0] = 0x13B5; return True; /* ARM */
    case GLX_RENDERER_DEVICE_ID_MESA: value[0] = 0; return True;
    case GLX_RENDERER_VERSION_MESA: value[0] = 0; value[1] = 1; value[2] = 0; return True;
    case GLX_RENDERER_ACCELERATED_MESA: value[0] = True; return True;
    case GLX_RENDERER_VIDEO_MEMORY_MESA: value[0] = 2048; return True;
    case GLX_RENDERER_UNIFIED_MEMORY_ARCHITECTURE_MESA: value[0] = True; return True;
    case GLX_RENDERER_PREFERRED_PROFILE_MESA: value[0] = GLX_CONTEXT_CORE_PROFILE_BIT_ARB; return True;
    case GLX_RENDERER_OPENGL_CORE_PROFILE_VERSION_MESA:
        value[0] = gl4a_caps.gl_major;
        value[1] = gl4a_caps.gl_minor;
        return True;
    case GLX_RENDERER_OPENGL_ES2_PROFILE_VERSION_MESA:
        value[0] = gl4a_caps.es_major;
        value[1] = gl4a_caps.es_minor;
        return True;
    case GLX_RENDERER_OPENGL_COMPATIBILITY_PROFILE_VERSION_MESA:
    case GLX_RENDERER_OPENGL_ES_PROFILE_VERSION_MESA:
        value[0] = value[1] = 0;
        return True;
    }
    return False;
}

EXPORT Bool glXQueryRendererIntegerMESA(Display *dpy, int screen, int renderer, int attribute,
                                        unsigned int *value)
{
    return renderer == 0 && glXQueryCurrentRendererIntegerMESA(attribute, value);
}

EXPORT const char *glXQueryCurrentRendererStringMESA(int attribute)
{
    if (!gl4a_driver_init())
        return NULL;
    switch (attribute) {
    case GLX_RENDERER_VENDOR_ID_MESA: return "GL4ALL";
    case GLX_RENDERER_DEVICE_ID_MESA: return gl4a_caps.renderer;
    }
    return NULL;
}

EXPORT const char *glXQueryRendererStringMESA(Display *dpy, int screen, int renderer,
                                              int attribute)
{
    return renderer == 0 ? glXQueryCurrentRendererStringMESA(attribute) : NULL;
}

/* SGIX_fbconfig / SGIX_pbuffer aliases */
EXPORT GLXFBConfig *glXChooseFBConfigSGIX(Display *dpy, int screen, int *attribList, int *n)
{
    return glXChooseFBConfig(dpy, screen, attribList, n);
}

EXPORT int glXGetFBConfigAttribSGIX(Display *dpy, GLXFBConfig config, int attribute, int *value)
{
    return glXGetFBConfigAttrib(dpy, config, attribute, value);
}

EXPORT XVisualInfo *glXGetVisualFromFBConfigSGIX(Display *dpy, GLXFBConfig config)
{
    return glXGetVisualFromFBConfig(dpy, config);
}

EXPORT GLXContext glXCreateContextWithConfigSGIX(Display *dpy, GLXFBConfig config,
                                                 int renderType, GLXContext shareList,
                                                 Bool direct)
{
    return glXCreateNewContext(dpy, config, renderType, shareList, direct);
}

/* ------------------------------------------------------------ proc address */

struct glx_proc {
    const char *name;
    void *fn;
};

#define P(n) { #n, (void *)n }
static const struct glx_proc glx_procs[] = {
    P(glXChooseFBConfig), P(glXChooseFBConfigSGIX), P(glXChooseVisual), P(glXCopyContext),
    P(glXCreateContext), P(glXCreateContextAttribsARB), P(glXCreateContextWithConfigSGIX),
    P(glXCreateGLXPixmap), P(glXCreateNewContext), P(glXCreatePbuffer), P(glXCreatePixmap),
    P(glXCreateWindow), P(glXDestroyContext), P(glXDestroyGLXPixmap), P(glXDestroyPbuffer),
    P(glXDestroyPixmap), P(glXDestroyWindow), P(glXGetClientString), P(glXGetConfig),
    P(glXGetContextIDEXT), P(glXGetCurrentContext), P(glXGetCurrentDisplay),
    P(glXGetCurrentDrawable), P(glXGetCurrentReadDrawable), P(glXGetFBConfigAttrib),
    P(glXGetFBConfigAttribSGIX), P(glXGetFBConfigs), P(glXGetSelectedEvent),
    P(glXGetSwapIntervalMESA), P(glXGetVisualFromFBConfig), P(glXGetVisualFromFBConfigSGIX),
    P(glXIsDirect), P(glXMakeContextCurrent), P(glXMakeCurrent), P(glXQueryContext),
    P(glXQueryCurrentRendererIntegerMESA), P(glXQueryCurrentRendererStringMESA),
    P(glXQueryDrawable), P(glXQueryExtension), P(glXQueryExtensionsString),
    P(glXQueryRendererIntegerMESA), P(glXQueryRendererStringMESA), P(glXQueryServerString),
    P(glXQueryVersion), P(glXSelectEvent), P(glXSwapBuffers), P(glXSwapIntervalEXT),
    P(glXSwapIntervalMESA), P(glXSwapIntervalSGI), P(glXUseXFont), P(glXWaitGL), P(glXWaitX),
};
#undef P

EXPORT void (*glXGetProcAddressARB(const GLubyte *name))(void)
{
    const char *n = (const char *)name;
    if (!n)
        return NULL;
    if (strncmp(n, "glX", 3) == 0) {
        for (unsigned i = 0; i < GL4A_ARRAY_SIZE(glx_procs); i++)
            if (strcmp(glx_procs[i].name, n) == 0)
                return (void (*)(void))glx_procs[i].fn;
        if (strcmp(n, "glXGetProcAddress") == 0 || strcmp(n, "glXGetProcAddressARB") == 0)
            return (void (*)(void))glXGetProcAddressARB;
        GL4A_TRACE("GLX: no entry point %s", n);
        return NULL;
    }
    void (*fn)(void) = (void (*)(void))gl4a_lookup_proc(n);
    if (!fn)
        GL4A_TRACE("GLX: no entry point %s", n);
    return fn;
}

EXPORT void (*glXGetProcAddress(const GLubyte *name))(void)
{
    return glXGetProcAddressARB(name);
}
