/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* GL4ALL driver backend: loads the system EGL / OpenGL ES driver and creates
 * the root ES context every GL4ALL context shares objects with. */
#include "gl4a_internal.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct gl4a_driver gl4a_drv = { .lock = PTHREAD_MUTEX_INITIALIZER };
struct gl4a_egl_fns gl4a_egl;

static char **es_exts;
static int num_es_exts;

static int cmp_str(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

bool gl4a_has_es_ext(const char *name)
{
    if (!es_exts)
        return false;
    return bsearch(&name, es_exts, num_es_exts, sizeof(char *), cmp_str) != NULL;
}

/* A library opened by bare name must be the system's (not e.g. Termux's glvnd
 * libEGL from $PREFIX/lib): accept it only from a system partition. */
static bool from_system(void *h, const char *probe)
{
    void *sym = dlsym(h, probe);
    Dl_info info;
    if (!sym || !dladdr(sym, &info) || !info.dli_fname)
        return false;
    static const char *const dirs[] = { "/system/", "/vendor/", "/apex/", "/odm/", "/product/",
                                        "/system_ext/" };
    for (unsigned i = 0; i < GL4A_ARRAY_SIZE(dirs); i++)
        if (strncmp(info.dli_fname, dirs[i], strlen(dirs[i])) == 0)
            return true;
    GL4A_DEBUG("ignoring %s: not a system library", info.dli_fname);
    return false;
}

static void *open_lib(const char *env, const char *const *candidates)
{
    const char *path = gl4a_getenv(env);
    if (path) {
        void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (!h)
            GL4A_ERROR("cannot open %s=%s: %s", env, path, dlerror());
        return h;
    }
    for (int i = 0; candidates[i]; i++) {
        void *h = dlopen(candidates[i], RTLD_NOW | RTLD_LOCAL);
        if (h && candidates[i][0] != '/' &&
            !from_system(h, strstr(candidates[i], "EGL") ? "eglGetDisplay" : "glGetString")) {
            dlclose(h);
            continue;
        }
        if (h) {
            GL4A_DEBUG("loaded %s", candidates[i]);
            return h;
        }
        GL4A_DEBUG("dlopen %s failed: %s", candidates[i], dlerror());
    }
    return NULL;
}

static void *es_getproc(const char *name, int is_ext)
{
    void *p = NULL;
    if (!is_ext)
        p = dlsym(gl4a_drv.gles_lib, name);
    if (!p)
        p = gl4a_egl.GetProcAddress(name);
    return p;
}

void *gl4a_driver_proc(const char *name)
{
    if (!gl4a_driver_init())
        return NULL;
    return es_getproc(name, 0);
}

static int has_ext_int(const char *name)
{
    return gl4a_has_es_ext(name);
}

static void load_es_extensions(void)
{
    typedef const GLubyte *(*getstringi_t)(GLenum, GLuint);
    typedef void (*getintegerv_t)(GLenum, GLint *);
    getstringi_t getstringi = (getstringi_t)es_getproc("glGetStringi", 0);
    getintegerv_t getintegerv = (getintegerv_t)es_getproc("glGetIntegerv", 0);
    GLint n = 0;
    getintegerv(GL_NUM_EXTENSIONS, &n);
    es_exts = calloc(n ? n : 1, sizeof(char *));
    /* GL4ALL_HIDE_ES_EXTENSIONS=all|EXT_a,EXT_b simulates weaker drivers (testing). */
    const char *hide = gl4a_getenv("GL4ALL_HIDE_ES_EXTENSIONS");
    for (GLint i = 0; i < n; i++) {
        const char *e = (const char *)getstringi(GL_EXTENSIONS, i);
        if (!e)
            continue;
        if (hide && (strcmp(hide, "all") == 0 || strstr(hide, e))) {
            GL4A_DEBUG("hiding driver extension %s", e);
            continue;
        }
        es_exts[num_es_exts++] = strdup(e);
    }
    qsort(es_exts, num_es_exts, sizeof(char *), cmp_str);
    GL4A_DEBUG("driver advertises %d ES extensions", num_es_exts);
}

/* Process exit: the driver's own destructors may run before applications'
 * atexit handlers (e.g. freeglut destroying its context). From here on, every
 * driver call becomes a no-op so late GL/GLX calls cannot crash. */
static uintptr_t noop_entry(void)
{
    return 0;
}

static uintptr_t noop_true(void)
{
    return 1; /* EGL_TRUE */
}

static uintptr_t noop_egl_success(void)
{
    return 0x3000; /* EGL_SUCCESS */
}

static void on_process_exit(void)
{
    gl4a_drv.exiting = true;
    void **fns = (void **)&gl4a_es;
    for (size_t i = 0; i < sizeof(gl4a_es) / sizeof(void *); i++)
        if (fns[i])
            fns[i] = (void *)noop_entry;
    gl4a_egl.MakeCurrent = (void *)noop_true;
    gl4a_egl.DestroyContext = (void *)noop_true;
    gl4a_egl.DestroySurface = (void *)noop_true;
    gl4a_egl.GetError = (void *)noop_egl_success;
    gl4a_egl.ReleaseThread = (void *)noop_true;
    gl4a_egl.CreateContext = (void *)noop_entry;
    gl4a_egl.CreatePbufferSurface = (void *)noop_entry;
    gl4a_egl.GetCurrentContext = (void *)noop_entry;
    gl4a_egl.CreateSyncKHR = (void *)noop_entry;
    gl4a_egl.DestroySyncKHR = (void *)noop_entry;
    gl4a_egl.ClientWaitSyncKHR = (void *)noop_entry;
}

static bool driver_init_locked(void)
{
#ifdef GL4ALL_APP_LIBRARY
    /* In an app's linker namespace the system libraries are public NDK libraries,
     * reachable by name; full paths are only a fallback. */
    static const char *const egl_paths[] = {
        "libEGL.so", "/system/lib64/libEGL.so", "/system/lib/libEGL.so", NULL };
    static const char *const gles_paths[] = {
        "libGLESv3.so", "libGLESv2.so", "/system/lib64/libGLESv3.so",
        "/system/lib64/libGLESv2.so", "/system/lib/libGLESv3.so", "/system/lib/libGLESv2.so", NULL };
#else
    /* Full paths first: in Termux a bare "libEGL.so" would find glvnd's libEGL in
     * $PREFIX/lib. Bare names last, as a fallback. */
    static const char *const egl_paths[] = {
        "/system/lib64/libEGL.so", "/system/lib/libEGL.so", "libEGL.so", NULL };
    static const char *const gles_paths[] = {
        "/system/lib64/libGLESv3.so", "/system/lib64/libGLESv2.so",
        "/system/lib/libGLESv3.so", "/system/lib/libGLESv2.so",
        "libGLESv3.so", "libGLESv2.so", NULL };
#endif

    gl4a_drv.egl_lib = open_lib("GL4ALL_EGL_LIBRARY", egl_paths);
    gl4a_drv.gles_lib = open_lib("GL4ALL_GLES_LIBRARY", gles_paths);
    if (!gl4a_drv.egl_lib || !gl4a_drv.gles_lib) {
        GL4A_ERROR("cannot load the system EGL/GLES driver");
        return false;
    }

#define LOAD(field, name) gl4a_egl.field = dlsym(gl4a_drv.egl_lib, name)
    LOAD(GetDisplay, "eglGetDisplay");
    LOAD(Initialize, "eglInitialize");
    LOAD(ChooseConfig, "eglChooseConfig");
    LOAD(GetConfigAttrib, "eglGetConfigAttrib");
    LOAD(BindAPI, "eglBindAPI");
    LOAD(CreateContext, "eglCreateContext");
    LOAD(DestroyContext, "eglDestroyContext");
    LOAD(CreatePbufferSurface, "eglCreatePbufferSurface");
    LOAD(DestroySurface, "eglDestroySurface");
    LOAD(MakeCurrent, "eglMakeCurrent");
    LOAD(GetCurrentContext, "eglGetCurrentContext");
    LOAD(GetError, "eglGetError");
    LOAD(QueryString, "eglQueryString");
    LOAD(GetProcAddress, "eglGetProcAddress");
    LOAD(ReleaseThread, "eglReleaseThread");
    LOAD(CreateWindowSurface, "eglCreateWindowSurface");
    LOAD(SwapBuffers, "eglSwapBuffers");
    LOAD(SwapInterval, "eglSwapInterval");
    LOAD(QuerySurface, "eglQuerySurface");
#undef LOAD
    if (!gl4a_egl.GetDisplay || !gl4a_egl.CreateContext || !gl4a_egl.GetProcAddress) {
        GL4A_ERROR("system libEGL is missing core entry points");
        return false;
    }
    gl4a_egl.CreateImageKHR = gl4a_egl.GetProcAddress("eglCreateImageKHR");
    gl4a_egl.DestroyImageKHR = gl4a_egl.GetProcAddress("eglDestroyImageKHR");
    gl4a_egl.CreateSyncKHR = gl4a_egl.GetProcAddress("eglCreateSyncKHR");
    gl4a_egl.DestroySyncKHR = gl4a_egl.GetProcAddress("eglDestroySyncKHR");
    gl4a_egl.ClientWaitSyncKHR = gl4a_egl.GetProcAddress("eglClientWaitSyncKHR");

    EGLDisplay dpy = gl4a_egl.GetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint maj = 0, min = 0;
    if (dpy == EGL_NO_DISPLAY || !gl4a_egl.Initialize(dpy, &maj, &min)) {
        GL4A_ERROR("eglInitialize failed (0x%x)", gl4a_egl.GetError());
        return false;
    }
    gl4a_drv.display = dpy;
    const char *egl_exts = gl4a_egl.QueryString(dpy, EGL_EXTENSIONS);
    GL4A_DEBUG("EGL %d.%d, extensions: %s", maj, min, egl_exts);
    bool surfaceless = egl_exts && strstr(egl_exts, "EGL_KHR_surfaceless_context");
    if (gl4a_env_bool("GL4ALL_NO_SURFACELESS", false))
        surfaceless = false;

    /* one config for every ES context; preferably one that also has windows, so
     * the contexts can present into Android windows (gl4allCreateWindowSurface) */
    static const EGLint cfg_es3_win[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR,
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT | EGL_WINDOW_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE };
    static const EGLint cfg_es3[] = {
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_NONE };
    EGLConfig cfg = NULL;
    EGLint ncfg = 0;
    if (gl4a_egl.ChooseConfig(dpy, cfg_es3_win, &cfg, 1, &ncfg) && ncfg >= 1) {
        gl4a_drv.window_config = true;
    } else if (!gl4a_egl.ChooseConfig(dpy, cfg_es3, &cfg, 1, &ncfg) || ncfg < 1) {
        GL4A_ERROR("no ES3-capable pbuffer EGLConfig");
        return false;
    }
    gl4a_drv.config = cfg;
    gl4a_egl.BindAPI(EGL_OPENGL_ES_API);

    /* Highest ES version the driver will give us (3.2 -> 3.1 -> 3.0). */
    static const int versions[][2] = { { 3, 2 }, { 3, 1 }, { 3, 0 } };
    const char *force = gl4a_getenv("GL4ALL_ES_VERSION"); /* e.g. "3.1" for testing */
    EGLContext root = EGL_NO_CONTEXT;
    for (unsigned i = 0; i < GL4A_ARRAY_SIZE(versions) && root == EGL_NO_CONTEXT; i++) {
        if (force) {
            int fm = 0, fn = 0;
            sscanf(force, "%d.%d", &fm, &fn);
            if (versions[i][0] * 10 + versions[i][1] > fm * 10 + fn)
                continue;
        }
        EGLint attrs[] = { EGL_CONTEXT_MAJOR_VERSION_KHR, versions[i][0],
                           EGL_CONTEXT_MINOR_VERSION_KHR, versions[i][1], EGL_NONE };
        root = gl4a_egl.CreateContext(dpy, cfg, EGL_NO_CONTEXT, attrs);
        if (root != EGL_NO_CONTEXT) {
            gl4a_drv.es_major = versions[i][0];
            gl4a_drv.es_minor = versions[i][1];
        }
    }
    if (root == EGL_NO_CONTEXT) {
        GL4A_ERROR("driver cannot create an OpenGL ES 3.x context");
        return false;
    }
    gl4a_drv.root_ctx = root;
    if (!surfaceless) {
        static const EGLint pb[] = { EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE };
        gl4a_drv.root_surf = gl4a_egl.CreatePbufferSurface(dpy, cfg, pb);
    }
    gl4a_caps.surfaceless = surfaceless;

    /* Probe with the root context, preserving whatever the thread had current. */
    void *(*get_cur_surf)(EGLint) = dlsym(gl4a_drv.egl_lib, "eglGetCurrentSurface");
    EGLContext prev_ctx = gl4a_egl.GetCurrentContext();
    EGLSurface prev_draw = get_cur_surf ? get_cur_surf(EGL_DRAW) : EGL_NO_SURFACE;
    EGLSurface prev_read = get_cur_surf ? get_cur_surf(EGL_READ) : EGL_NO_SURFACE;
    EGLSurface s = surfaceless ? EGL_NO_SURFACE : gl4a_drv.root_surf;
    if (!gl4a_egl.MakeCurrent(dpy, s, s, root)) {
        GL4A_ERROR("cannot make the root ES context current (0x%x)", gl4a_egl.GetError());
        return false;
    }
    load_es_extensions();
    gl4a_es_table_load(es_getproc, has_ext_int);
    gl4a_caps_init();
    gl4a_egl.MakeCurrent(dpy, prev_draw, prev_read, prev_ctx);
    if (prev_ctx == EGL_NO_CONTEXT)
        gl4a_egl.MakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);

    /* registered after the driver was loaded, so it runs before its destructors */
    atexit(on_process_exit);
    GL4A_INFO("driver: %s / %s / %s -> reporting OpenGL %d.%d core",
              gl4a_caps.es_vendor, gl4a_caps.es_renderer, gl4a_caps.es_version,
              gl4a_caps.gl_major, gl4a_caps.gl_minor);
    return true;
}

bool gl4a_driver_init(void)
{
    if (GL4A_LIKELY(gl4a_drv.initialized))
        return true;
    pthread_mutex_lock(&gl4a_drv.lock);
    if (!gl4a_drv.initialized && !gl4a_drv.failed) {
        if (driver_init_locked())
            __atomic_store_n(&gl4a_drv.initialized, true, __ATOMIC_RELEASE);
        else
            gl4a_drv.failed = true;
    }
    pthread_mutex_unlock(&gl4a_drv.lock);
    return gl4a_drv.initialized;
}
