/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* EGL desktop-GL test through glvnd's libEGL with GL4ALL as EGL vendor:
 *   1. surfaceless platform, no-config context, render into an FBO;
 *   2. pbuffer surface on the default display;
 *   3. X11 window surface (if DISPLAY is set), eglSwapBuffers + XGetImage. */
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/glcorearb.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

#define P(type, name) static type name
P(PFNGLGETSTRINGPROC, pGetString);
P(PFNGLCLEARCOLORPROC, pClearColor);
P(PFNGLCLEARPROC, pClear);
P(PFNGLREADPIXELSPROC, pReadPixels);
P(PFNGLGENFRAMEBUFFERSPROC, pGenFramebuffers);
P(PFNGLBINDFRAMEBUFFERPROC, pBindFramebuffer);
P(PFNGLGENRENDERBUFFERSPROC, pGenRenderbuffers);
P(PFNGLBINDRENDERBUFFERPROC, pBindRenderbuffer);
P(PFNGLRENDERBUFFERSTORAGEPROC, pRenderbufferStorage);
P(PFNGLFRAMEBUFFERRENDERBUFFERPROC, pFramebufferRenderbuffer);

static void load(void)
{
#define L(v, n) v = (void *)eglGetProcAddress(n)
    L(pGetString, "glGetString"); L(pClearColor, "glClearColor"); L(pClear, "glClear");
    L(pReadPixels, "glReadPixels"); L(pGenFramebuffers, "glGenFramebuffers");
    L(pBindFramebuffer, "glBindFramebuffer"); L(pGenRenderbuffers, "glGenRenderbuffers");
    L(pBindRenderbuffer, "glBindRenderbuffer"); L(pRenderbufferStorage, "glRenderbufferStorage");
    L(pFramebufferRenderbuffer, "glFramebufferRenderbuffer");
}

static EGLContext make_context(EGLDisplay d, EGLConfig cfg)
{
    eglBindAPI(EGL_OPENGL_API);
    static const EGLint attrs[] = { EGL_CONTEXT_MAJOR_VERSION, 4, EGL_CONTEXT_MINOR_VERSION, 3,
                                    EGL_CONTEXT_OPENGL_PROFILE_MASK,
                                    EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT, EGL_NONE };
    return eglCreateContext(d, cfg, EGL_NO_CONTEXT, attrs);
}

static void test_surfaceless(void)
{
    PFNEGLGETPLATFORMDISPLAYEXTPROC getPlatformDisplay =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay d = getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    CHECK(d != EGL_NO_DISPLAY, "surfaceless display");
    EGLint maj, min;
    CHECK(eglInitialize(d, &maj, &min), "eglInitialize (surfaceless) 0x%x", eglGetError());
    printf("EGL vendor: %s, version %s\n", eglQueryString(d, EGL_VENDOR), eglQueryString(d, EGL_VERSION));
    EGLContext c = make_context(d, EGL_NO_CONFIG_KHR);
    CHECK(c != EGL_NO_CONTEXT, "context (surfaceless) 0x%x", eglGetError());
    CHECK(eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, c), "make current surfaceless");
    load();
    printf("surfaceless GL_VERSION: %s\n", pGetString(GL_VERSION));
    GLuint fbo, rb;
    pGenFramebuffers(1, &fbo);
    pBindFramebuffer(GL_FRAMEBUFFER, fbo);
    pGenRenderbuffers(1, &rb);
    pBindRenderbuffer(GL_RENDERBUFFER, rb);
    pRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, 4, 4);
    pFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
    pClearColor(0, 0, 1, 1);
    pClear(GL_COLOR_BUFFER_BIT);
    unsigned char px[4] = { 0 };
    pReadPixels(0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK(px[2] == 255 && px[0] == 0, "surfaceless FBO clear %d %d %d", px[0], px[1], px[2]);
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroyContext(d, c);
    eglTerminate(d);
}

static void test_pbuffer(EGLDisplay d)
{
    static const EGLint cattrs[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE,
                                     EGL_OPENGL_BIT, EGL_RED_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_NONE };
    EGLConfig cfg;
    EGLint n = 0;
    CHECK(eglChooseConfig(d, cattrs, &cfg, 1, &n) && n == 1, "pbuffer config");
    if (!n)
        return;
    static const EGLint pattrs[] = { EGL_WIDTH, 16, EGL_HEIGHT, 8, EGL_NONE };
    EGLSurface s = eglCreatePbufferSurface(d, cfg, pattrs);
    EGLContext c = make_context(d, cfg);
    CHECK(s != EGL_NO_SURFACE && c != EGL_NO_CONTEXT, "pbuffer surface/context 0x%x", eglGetError());
    CHECK(eglMakeCurrent(d, s, s, c), "make current pbuffer");
    pClearColor(1, 0, 0, 1);
    pClear(GL_COLOR_BUFFER_BIT);
    unsigned char px[4] = { 0 };
    pReadPixels(15, 7, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);
    CHECK(px[0] == 255, "pbuffer clear %d %d %d", px[0], px[1], px[2]);
    EGLint w = 0;
    eglQuerySurface(d, s, EGL_WIDTH, &w);
    CHECK(w == 16, "pbuffer width %d", w);
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(d, s);
    eglDestroyContext(d, c);
}

static void test_window(Display *x, EGLDisplay d)
{
    static const EGLint cattrs[] = { EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE,
                                     EGL_OPENGL_BIT, EGL_RED_SIZE, 8, EGL_NONE };
    EGLConfig cfg;
    EGLint n = 0, vid = 0;
    CHECK(eglChooseConfig(d, cattrs, &cfg, 1, &n) && n == 1, "window config");
    if (!n)
        return;
    eglGetConfigAttrib(d, cfg, EGL_NATIVE_VISUAL_ID, &vid);
    Window win = XCreateSimpleWindow(x, DefaultRootWindow(x), 0, 0, 96, 64, 0, 0, 0);
    XMapWindow(x, win);
    XSync(x, False);
    EGLSurface s = eglCreateWindowSurface(d, cfg, (EGLNativeWindowType)(uintptr_t)win, NULL);
    EGLContext c = make_context(d, cfg);
    CHECK(s != EGL_NO_SURFACE && c != EGL_NO_CONTEXT, "window surface/context 0x%x", eglGetError());
    CHECK(eglMakeCurrent(d, s, s, c), "make current window");
    eglSwapInterval(d, 0);
    pClearColor(0, 1, 0, 1);
    pClear(GL_COLOR_BUFFER_BIT);
    CHECK(eglSwapBuffers(d, s), "eglSwapBuffers 0x%x", eglGetError());
    eglWaitGL();
    /* async presentation: give the presenter a moment */
    unsigned long px = 0;
    for (int tries = 0; tries < 50 && (px & 0xffffff) != 0x00ff00; tries++) {
        XImage *img = XGetImage(x, win, 0, 0, 96, 64, AllPlanes, ZPixmap);
        px = img ? XGetPixel(img, 40, 30) : 0;
        if (img)
            XDestroyImage(img);
        if ((px & 0xffffff) != 0x00ff00) {
            struct timespec ts = { 0, 20000000 };
            nanosleep(&ts, NULL);
        }
    }
    CHECK((px & 0xffffff) == 0x00ff00, "window contents 0x%lx", px);
    eglMakeCurrent(d, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(d, s);
    eglDestroyContext(d, c);
    XDestroyWindow(x, win);
}

int main(void)
{
    test_surfaceless();
    Display *x = getenv("DISPLAY") ? XOpenDisplay(NULL) : NULL;
    if (x) {
        EGLDisplay d = eglGetPlatformDisplay(EGL_PLATFORM_X11_KHR, x, NULL);
        CHECK(d != EGL_NO_DISPLAY && eglInitialize(d, NULL, NULL), "X11 display 0x%x", eglGetError());
        test_pbuffer(d);
        test_window(x, d);
        eglTerminate(d);
        XCloseDisplay(x);
    } else {
        fprintf(stderr, "egl_core: no DISPLAY, X11 tests skipped\n");
    }
    fprintf(stderr, failures ? "egl_core: %d failure(s)\n" : "egl_core: OK\n", failures);
    return failures ? 1 : 0;
}
