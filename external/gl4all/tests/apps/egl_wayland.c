/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* GL4ALL's EGL on the Wayland platform: an xdg-shell window drawn by an
 * OpenGL ES 3.0 and a desktop OpenGL 4.x core context, checked by capturing the
 * compositor's output (weston_capture_v1). Without $WAYLAND_DISPLAY it starts
 * its own headless weston (kiosk shell, pixman renderer). */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <wayland-client.h>
#include <wayland-egl.h>

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdbool.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "weston-output-capture-client-protocol.h"
#include "xdg-shell-client-protocol.h"

#define OUT_W 320
#define OUT_H 240

static int failures;
#define CHECK(cond, ...)                                    \
    do {                                                    \
        if (!(cond)) {                                      \
            fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
            fprintf(stderr, __VA_ARGS__);                   \
            fputc('\n', stderr);                            \
            failures++;                                     \
        }                                                   \
    } while (0)

static pid_t weston_pid;
static char socket_name[64];

static void stop_weston(void)
{
    if (weston_pid > 0) {
        kill(weston_pid, SIGTERM);
        waitpid(weston_pid, NULL, 0);
        weston_pid = 0;
    }
}

/* starts a headless weston; returns false (test skipped) if it cannot run */
static bool start_weston(void)
{
    if (!getenv("XDG_RUNTIME_DIR"))
        setenv("XDG_RUNTIME_DIR", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp", 1);
    snprintf(socket_name, sizeof(socket_name), "gl4all-test-%d", (int)getpid());
    char sock_arg[96], w_arg[32], h_arg[32];
    snprintf(sock_arg, sizeof(sock_arg), "--socket=%s", socket_name);
    snprintf(w_arg, sizeof(w_arg), "--width=%d", OUT_W);
    snprintf(h_arg, sizeof(h_arg), "--height=%d", OUT_H);
    weston_pid = fork();
    if (weston_pid == 0) {
        int null = open("/dev/null", O_WRONLY);
        dup2(null, 1);
        dup2(null, 2);
        unsetenv("WAYLAND_DISPLAY");
        unsetenv("DISPLAY");
        execlp("weston", "weston", "--backend=headless", "--renderer=pixman", "--shell=kiosk",
               "--debug", "--idle-time=0", w_arg, h_arg, sock_arg, (char *)NULL);
        _exit(127);
    }
    if (weston_pid < 0)
        return false;
    atexit(stop_weston);
    char path[512];
    snprintf(path, sizeof(path), "%s/%s", getenv("XDG_RUNTIME_DIR"), socket_name);
    for (int i = 0; i < 100; i++) {
        struct stat st;
        if (stat(path, &st) == 0) {
            setenv("WAYLAND_DISPLAY", socket_name, 1);
            return true;
        }
        if (waitpid(weston_pid, NULL, WNOHANG) == weston_pid) {
            weston_pid = 0;
            return false;
        }
        usleep(50000);
    }
    return false;
}

/* ------------------------------------------------------------ wayland */

static struct wl_compositor *compositor;
static struct xdg_wm_base *wm_base;
static struct wl_shm *shm;
static struct wl_output *output;
static struct weston_capture_v1 *capture;
static int conf_w, conf_h;
static bool configured;

static void wm_ping(void *d, struct xdg_wm_base *b, uint32_t serial)
{
    xdg_wm_base_pong(b, serial);
}
static const struct xdg_wm_base_listener wm_listener = { wm_ping };

static void reg_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t v)
{
    if (!strcmp(iface, wl_compositor_interface.name))
        compositor = wl_registry_bind(r, name, &wl_compositor_interface, v < 4 ? v : 4);
    else if (!strcmp(iface, xdg_wm_base_interface.name)) {
        wm_base = wl_registry_bind(r, name, &xdg_wm_base_interface, 1);
        xdg_wm_base_add_listener(wm_base, &wm_listener, NULL);
    } else if (!strcmp(iface, wl_shm_interface.name))
        shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    else if (!strcmp(iface, wl_output_interface.name) && !output)
        output = wl_registry_bind(r, name, &wl_output_interface, 1);
    else if (!strcmp(iface, weston_capture_v1_interface.name))
        capture = wl_registry_bind(r, name, &weston_capture_v1_interface, 1);
}
static void reg_remove(void *d, struct wl_registry *r, uint32_t name)
{
}
static const struct wl_registry_listener reg_listener = { reg_global, reg_remove };

static void xs_configure(void *d, struct xdg_surface *s, uint32_t serial)
{
    xdg_surface_ack_configure(s, serial);
    configured = true;
}
static const struct xdg_surface_listener xs_listener = { xs_configure };

static void top_configure(void *d, struct xdg_toplevel *t, int32_t w, int32_t h, struct wl_array *st)
{
    if (w > 0 && h > 0) {
        conf_w = w;
        conf_h = h;
    }
}
static void top_close(void *d, struct xdg_toplevel *t)
{
}
static const struct xdg_toplevel_listener top_listener = { top_configure, top_close };

/* capture of the compositor's output */
static int cap_w, cap_h;
static uint32_t cap_format;
static int cap_state; /* 0 pending, 1 complete, 2 retry, 3 failed */

static void cap_format_ev(void *d, struct weston_capture_source_v1 *s, uint32_t f)
{
    cap_format = f;
}
static void cap_size(void *d, struct weston_capture_source_v1 *s, int32_t w, int32_t h)
{
    cap_w = w;
    cap_h = h;
}
static void cap_complete(void *d, struct weston_capture_source_v1 *s)
{
    cap_state = 1;
}
static void cap_retry(void *d, struct weston_capture_source_v1 *s)
{
    cap_state = 2;
}
static void cap_failed(void *d, struct weston_capture_source_v1 *s, const char *msg)
{
    fprintf(stderr, "capture failed: %s\n", msg ? msg : "?");
    cap_state = 3;
}
static void cap_formats_done(void *d, struct weston_capture_source_v1 *s)
{
}
static const struct weston_capture_source_v1_listener cap_listener = {
    cap_format_ev, cap_size, cap_complete, cap_retry, cap_failed, cap_formats_done,
};

static int shm_fd(size_t size)
{
    int fd = (int)syscall(__NR_memfd_create, "egl-wayland-test", 1);
    if (fd >= 0 && ftruncate(fd, (off_t)size) < 0) {
        close(fd);
        fd = -1;
    }
    return fd;
}

/* captures the output; keeps presenting frames (draw) while waiting so the
 * compositor repaints. Returns the XRGB pixels (malloc'd) or NULL. */
static uint32_t *capture_output(struct wl_display *dpy, void (*draw)(void *), void *arg)
{
    struct weston_capture_source_v1 *src =
        weston_capture_v1_create(capture, output, WESTON_CAPTURE_V1_SOURCE_FRAMEBUFFER);
    weston_capture_source_v1_add_listener(src, &cap_listener, NULL);
    cap_w = cap_h = 0;
    wl_display_roundtrip(dpy);
    if (cap_w <= 0 || cap_h <= 0) {
        weston_capture_source_v1_destroy(src);
        return NULL;
    }
    size_t size = (size_t)cap_w * cap_h * 4;
    int fd = shm_fd(size);
    uint32_t *data = fd >= 0 ? mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    if (data == MAP_FAILED) {
        weston_capture_source_v1_destroy(src);
        return NULL;
    }
    uint32_t fmt = cap_format == 0x34325258 ? WL_SHM_FORMAT_XRGB8888
                 : cap_format == 0x34325241 ? WL_SHM_FORMAT_ARGB8888 : cap_format;
    struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int32_t)size);
    struct wl_buffer *buf = wl_shm_pool_create_buffer(pool, 0, cap_w, cap_h, cap_w * 4, fmt);
    wl_shm_pool_destroy(pool);
    close(fd);
    uint32_t *result = NULL;
    for (int attempt = 0; attempt < 20 && !result; attempt++) {
        cap_state = 0;
        weston_capture_source_v1_capture(src, buf);
        for (int i = 0; i < 50 && cap_state == 0; i++) {
            draw(arg); /* new frame: the compositor repaints and captures */
            wl_display_roundtrip(dpy);
        }
        if (cap_state == 1) {
            result = malloc(size);
            memcpy(result, data, size);
        } else if (cap_state == 3) {
            break;
        }
    }
    wl_buffer_destroy(buf);
    munmap(data, size);
    weston_capture_source_v1_destroy(src);
    return result;
}

/* ------------------------------------------------------------ test */

struct scene {
    EGLDisplay edpy;
    EGLSurface surf;
    float r, g, b; /* top-left quadrant; the rest is blue-ish */
};

static void draw_scene(void *arg)
{
    struct scene *sc = arg;
    EGLint w = 0, h = 0;
    eglQuerySurface(sc->edpy, sc->surf, EGL_WIDTH, &w);
    eglQuerySurface(sc->edpy, sc->surf, EGL_HEIGHT, &h);
    glViewport(0, 0, w, h);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, h / 2, w / 2, h - h / 2); /* GL origin is bottom left: this is the top left */
    glClearColor(sc->r, sc->g, sc->b, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    CHECK(eglSwapBuffers(sc->edpy, sc->surf), "eglSwapBuffers: 0x%x", eglGetError());
}

static uint32_t px(const uint32_t *img, int x, int y)
{
    return img[(size_t)y * cap_w + x] & 0xffffff;
}

static void check_capture(struct wl_display *dpy, struct scene *sc, uint32_t want_tl, const char *what)
{
    uint32_t *img = capture_output(dpy, draw_scene, sc);
    CHECK(img, "%s: could not capture the compositor output", what);
    if (!img)
        return;
    uint32_t tl = px(img, cap_w / 4, cap_h / 4), br = px(img, cap_w * 3 / 4, cap_h * 3 / 4);
    uint32_t tr = px(img, cap_w * 3 / 4, cap_h / 4);
    printf("%s: captured %dx%d, top-left %06x top-right %06x bottom-right %06x\n", what, cap_w,
           cap_h, tl, tr, br);
    CHECK(tl == want_tl, "%s: top-left is %06x, expected %06x", what, tl, want_tl);
    CHECK(tr == 0x0000ff && br == 0x0000ff, "%s: rest is %06x / %06x, expected blue", what, tr, br);
    free(img);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!getenv("WAYLAND_DISPLAY") && !start_weston()) {
        printf("SKIP: no Wayland compositor (weston) available\n");
        return 77;
    }
    struct wl_display *dpy = wl_display_connect(NULL);
    if (!dpy) {
        printf("SKIP: cannot connect to the Wayland display\n");
        return 77;
    }
    struct wl_registry *reg = wl_display_get_registry(dpy);
    wl_registry_add_listener(reg, &reg_listener, NULL);
    wl_display_roundtrip(dpy);
    if (!compositor || !wm_base || !shm || !output) {
        printf("SKIP: compositor lacks wl_compositor / xdg_wm_base / wl_shm / wl_output\n");
        return 77;
    }

    /* client extensions and platform display */
    const char *cext = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);
    CHECK(cext && strstr(cext, "EGL_KHR_platform_wayland"), "no EGL_KHR_platform_wayland in %s",
          cext ? cext : "(null)");
    EGLDisplay edpy = eglGetPlatformDisplay(EGL_PLATFORM_WAYLAND_KHR, dpy, NULL);
    CHECK(edpy != EGL_NO_DISPLAY, "eglGetPlatformDisplay(WAYLAND) failed");
    CHECK(eglGetDisplay((EGLNativeDisplayType)dpy) == edpy,
          "eglGetDisplay(wl_display) did not detect the Wayland platform");
    EGLint major, minor;
    CHECK(eglInitialize(edpy, &major, &minor), "eglInitialize: 0x%x", eglGetError());
    printf("EGL %d.%d %s, client APIs: %s\n", major, minor, eglQueryString(edpy, EGL_VENDOR),
           eglQueryString(edpy, EGL_CLIENT_APIS));

    const EGLint cattrs[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE,
                              EGL_OPENGL_ES3_BIT | EGL_OPENGL_BIT, EGL_RED_SIZE, 8,
                              EGL_ALPHA_SIZE, 0, EGL_NONE };
    EGLConfig cfg;
    EGLint n = 0;
    CHECK(eglChooseConfig(edpy, cattrs, &cfg, 1, &n) && n == 1, "no window config");
    EGLint vid = 0;
    eglGetConfigAttrib(edpy, cfg, EGL_NATIVE_VISUAL_ID, &vid);
    printf("config native visual 0x%x\n", vid);

    /* xdg toplevel; kiosk shell makes it fullscreen */
    struct wl_surface *wsurf = wl_compositor_create_surface(compositor);
    struct xdg_surface *xs = xdg_wm_base_get_xdg_surface(wm_base, wsurf);
    xdg_surface_add_listener(xs, &xs_listener, NULL);
    struct xdg_toplevel *top = xdg_surface_get_toplevel(xs);
    xdg_toplevel_add_listener(top, &top_listener, NULL);
    xdg_toplevel_set_title(top, "GL4ALL EGL Wayland test");
    wl_surface_commit(wsurf);
    while (!configured && wl_display_dispatch(dpy) >= 0)
        ;
    int w = conf_w ? conf_w : 200, h = conf_h ? conf_h : 150;
    /* start at another size: the configured size arrives through a resize */
    struct wl_egl_window *ewin = wl_egl_window_create(wsurf, 64, 48);
    EGLSurface surf = eglCreateWindowSurface(edpy, cfg, (EGLNativeWindowType)ewin, NULL);
    CHECK(surf != EGL_NO_SURFACE, "eglCreateWindowSurface: 0x%x", eglGetError());
    if (surf == EGL_NO_SURFACE)
        return 1;
    EGLint sw = 0, sh = 0;
    eglQuerySurface(edpy, surf, EGL_WIDTH, &sw);
    eglQuerySurface(edpy, surf, EGL_HEIGHT, &sh);
    CHECK(sw == 64 && sh == 48, "initial surface size %dx%d, expected 64x48", sw, sh);
    wl_egl_window_resize(ewin, w, h, 0, 0);
    eglQuerySurface(edpy, surf, EGL_WIDTH, &sw);
    eglQuerySurface(edpy, surf, EGL_HEIGHT, &sh);
    CHECK(sw == w && sh == h, "resized surface %dx%d, expected %dx%d", sw, sh, w, h);

    /* OpenGL ES 3.0 */
    CHECK(eglBindAPI(EGL_OPENGL_ES_API), "eglBindAPI(ES)");
    const EGLint es_attrs[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_NONE };
    EGLContext es = eglCreateContext(edpy, cfg, EGL_NO_CONTEXT, es_attrs);
    CHECK(es != EGL_NO_CONTEXT, "ES 3.0 context: 0x%x", eglGetError());
    struct scene sc = { edpy, surf, 1.0f, 0.0f, 0.0f };
    if (es != EGL_NO_CONTEXT && eglMakeCurrent(edpy, surf, surf, es)) {
        printf("ES context: %s\n", (const char *)glGetString(GL_VERSION));
        CHECK(!strncmp((const char *)glGetString(GL_VERSION), "OpenGL ES 3", 11), "not an ES 3 context");
        for (int i = 0; i < 5; i++)
            draw_scene(&sc);
        if (capture)
            check_capture(dpy, &sc, 0xff0000, "ES 3.0");
        eglSwapInterval(edpy, 0);
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        for (int i = 0; i < 60; i++)
            draw_scene(&sc);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        printf("ES: 60 frames with swap interval 0 in %.1f ms\n",
               (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6);
        eglSwapInterval(edpy, 1);
        CHECK(glGetError() == GL_NO_ERROR, "GL error in the ES context");
    }

    /* desktop OpenGL core */
    CHECK(eglBindAPI(EGL_OPENGL_API), "eglBindAPI(OPENGL)");
    const EGLint gl_attrs[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 3,
                                EGL_CONTEXT_OPENGL_PROFILE_MASK,
                                EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE };
    EGLContext gl = eglCreateContext(edpy, cfg, EGL_NO_CONTEXT, gl_attrs);
    CHECK(gl != EGL_NO_CONTEXT, "desktop GL context: 0x%x", eglGetError());
    if (gl != EGL_NO_CONTEXT && eglMakeCurrent(edpy, surf, surf, gl)) {
        printf("GL context: %s\n", (const char *)glGetString(GL_VERSION));
        sc.r = 0.0f;
        sc.g = 1.0f;
        for (int i = 0; i < 5; i++)
            draw_scene(&sc);
        if (capture)
            check_capture(dpy, &sc, 0x00ff00, "desktop GL");
        CHECK(glGetError() == GL_NO_ERROR, "GL error in the desktop context");
    }
    if (!capture)
        printf("note: compositor has no weston_capture_v1 (run weston with --debug); pixels not checked\n");

    eglMakeCurrent(edpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    CHECK(eglDestroySurface(edpy, surf), "eglDestroySurface");
    wl_egl_window_destroy(ewin);
    if (es != EGL_NO_CONTEXT)
        eglDestroyContext(edpy, es);
    if (gl != EGL_NO_CONTEXT)
        eglDestroyContext(edpy, gl);
    eglTerminate(edpy);
    xdg_toplevel_destroy(top);
    xdg_surface_destroy(xs);
    wl_surface_destroy(wsurf);
    wl_display_disconnect(dpy);
    printf(failures ? "FAILED (%d)\n" : "OK\n", failures);
    return failures ? 1 : 0;
}
