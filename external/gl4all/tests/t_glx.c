/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* GLX end-to-end test: FBConfig selection, GL 4.3 core context via
 * glXCreateContextAttribsARB, rendering, glXSwapBuffers, and reading the X
 * window back to verify the presented frame. Skips without $DISPLAY. */
#include <GL/glcorearb.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include "../src/glx/glx_defs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern GLXFBConfig *glXChooseFBConfig(Display *, int, const int *, int *);
extern XVisualInfo *glXGetVisualFromFBConfig(Display *, GLXFBConfig);
extern void (*glXGetProcAddressARB(const GLubyte *))(void);
extern Bool glXMakeCurrent(Display *, GLXDrawable, GLXContext);
extern void glXSwapBuffers(Display *, GLXDrawable);
extern void glXDestroyContext(Display *, GLXContext);
extern const char *glXQueryExtensionsString(Display *, int);
typedef GLXContext (*create_ctx_fn)(Display *, GLXFBConfig, GLXContext, Bool, const int *);

static int failures;
#define CHECK(c, ...) do { if (!(c)) { failures++; fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); fprintf(stderr, __VA_ARGS__); fprintf(stderr, "\n"); } } while (0)

int main(void)
{
    Display *dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "t_glx: no X display, skipping\n");
        return 77;
    }
    int screen = DefaultScreen(dpy);
    CHECK(strstr(glXQueryExtensionsString(dpy, screen), "GLX_ARB_create_context_profile"),
          "missing create_context_profile");
    static const int attrs[] = { GLX_X_RENDERABLE, True, GLX_DRAWABLE_TYPE, GLX_WINDOW_BIT,
                                 GLX_RENDER_TYPE, GLX_RGBA_BIT, GLX_RED_SIZE, 8, GLX_GREEN_SIZE, 8,
                                 GLX_BLUE_SIZE, 8, GLX_DEPTH_SIZE, 24, GLX_STENCIL_SIZE, 8,
                                 GLX_DOUBLEBUFFER, True, None };
    int n = 0;
    GLXFBConfig *cfgs = glXChooseFBConfig(dpy, screen, attrs, &n);
    CHECK(cfgs && n > 0, "no fbconfigs");
    if (!cfgs)
        return 1;
    XVisualInfo *vi = glXGetVisualFromFBConfig(dpy, cfgs[0]);
    XSetWindowAttributes swa = { 0 };
    swa.colormap = XCreateColormap(dpy, RootWindow(dpy, screen), vi->visual, AllocNone);
    swa.event_mask = ExposureMask | StructureNotifyMask;
    Window win = XCreateWindow(dpy, RootWindow(dpy, screen), 0, 0, 128, 96, 0, vi->depth,
                               InputOutput, vi->visual, CWColormap | CWEventMask, &swa);
    XMapWindow(dpy, win);
    XSync(dpy, False);

    create_ctx_fn create = (create_ctx_fn)glXGetProcAddressARB(
        (const GLubyte *)"glXCreateContextAttribsARB");
    static const int cattrs[] = { GLX_CONTEXT_MAJOR_VERSION_ARB, 4, GLX_CONTEXT_MINOR_VERSION_ARB,
                                  3, GLX_CONTEXT_PROFILE_MASK_ARB,
                                  GLX_CONTEXT_CORE_PROFILE_BIT_ARB, None };
    GLXContext ctx = create(dpy, cfgs[0], NULL, True, cattrs);
    CHECK(ctx, "no 4.3 context");
    if (!ctx)
        return 1;
    CHECK(glXMakeCurrent(dpy, win, ctx), "make current");

    PFNGLGETSTRINGPROC getString = (PFNGLGETSTRINGPROC)glXGetProcAddressARB((const GLubyte *)"glGetString");
    PFNGLCLEARCOLORPROC clearColor = (PFNGLCLEARCOLORPROC)glXGetProcAddressARB((const GLubyte *)"glClearColor");
    PFNGLCLEARPROC clear = (PFNGLCLEARPROC)glXGetProcAddressARB((const GLubyte *)"glClear");
    PFNGLSCISSORPROC scissor = (PFNGLSCISSORPROC)glXGetProcAddressARB((const GLubyte *)"glScissor");
    PFNGLENABLEPROC enable = (PFNGLENABLEPROC)glXGetProcAddressARB((const GLubyte *)"glEnable");
    PFNGLDISABLEPROC disable = (PFNGLDISABLEPROC)glXGetProcAddressARB((const GLubyte *)"glDisable");
    PFNGLGETINTEGERVPROC getIntegerv = (PFNGLGETINTEGERVPROC)glXGetProcAddressARB((const GLubyte *)"glGetIntegerv");
    printf("GL_VERSION: %s\n", getString(GL_VERSION));
    GLint vp[4];
    getIntegerv(GL_VIEWPORT, vp);
    CHECK(vp[2] == 128 && vp[3] == 96, "initial viewport %dx%d", vp[2], vp[3]);

    /* green background, red rectangle in the bottom-left quadrant, blue in the
     * top-right one: catches flipped and channel-swapped presentation */
    clearColor(0, 1, 0, 1);
    clear(GL_COLOR_BUFFER_BIT);
    enable(GL_SCISSOR_TEST);
    scissor(0, 0, 64, 48);
    clearColor(1, 0, 0, 1);
    clear(GL_COLOR_BUFFER_BIT);
    scissor(64, 48, 64, 48);
    clearColor(0, 0, 1, 1);
    clear(GL_COLOR_BUFFER_BIT);
    disable(GL_SCISSOR_TEST);
    glXSwapBuffers(dpy, win);
    extern void glXWaitGL(void);
    glXWaitGL(); /* presentation may be asynchronous */
    XSync(dpy, False);

    XImage *img = XGetImage(dpy, win, 0, 0, 128, 96, AllPlanes, ZPixmap);
    CHECK(img, "XGetImage");
    if (img) {
        unsigned long top_left = XGetPixel(img, 10, 10);    /* X origin is top-left */
        unsigned long bottom_left = XGetPixel(img, 10, 90);
        printf("top-left 0x%06lx bottom-left 0x%06lx\n", top_left & 0xffffff, bottom_left & 0xffffff);
        CHECK((top_left & 0xffffff) == 0x00ff00, "top-left should be green: 0x%lx", top_left);
        CHECK((bottom_left & 0xffffff) == 0xff0000, "bottom-left should be red: 0x%lx", bottom_left);
        unsigned long top_right = XGetPixel(img, 118, 10);
        CHECK((top_right & 0xffffff) == 0x0000ff, "top-right should be blue: 0x%lx", top_right);
        XDestroyImage(img);
    }

    /* resize handling */
    XResizeWindow(dpy, win, 200, 150);
    XSync(dpy, False);
    glXSwapBuffers(dpy, win);
    glXMakeCurrent(dpy, win, ctx);
    GLint dims[4];
    getIntegerv(GL_VIEWPORT, dims);
    unsigned w = 0;
    extern void glXQueryDrawable(Display *, GLXDrawable, int, unsigned *);
    glXQueryDrawable(dpy, win, GLX_WIDTH, &w);
    CHECK(w == 200, "drawable width after resize %u", w);

    /* OpenGL ES 3.0 context (GLX_EXT_create_context_es2_profile): the driver's API,
     * with GL4ALL's default framebuffer seen as framebuffer 0 */
    CHECK(strstr(glXQueryExtensionsString(dpy, screen), "GLX_EXT_create_context_es2_profile"),
          "missing GLX_EXT_create_context_es2_profile");
    static const int esattrs[] = { GLX_CONTEXT_MAJOR_VERSION_ARB, 3, GLX_CONTEXT_MINOR_VERSION_ARB,
                                   0, GLX_CONTEXT_PROFILE_MASK_ARB,
                                   GLX_CONTEXT_ES2_PROFILE_BIT_EXT, None };
    GLXContext esctx = create(dpy, cfgs[0], NULL, True, esattrs);
    CHECK(esctx, "no ES 3.0 context");
    if (esctx) {
        CHECK(glXMakeCurrent(dpy, win, esctx), "make ES context current");
        const char *ver = (const char *)getString(GL_VERSION);
        printf("ES GL_VERSION: %s\n", ver);
        CHECK(ver && strncmp(ver, "OpenGL ES 3", 11) == 0, "ES version string %s", ver);
        GLint fb = -1;
        getIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
        CHECK(fb == 0, "ES default framebuffer binding %d", fb);
        PFNGLCREATESHADERPROC createShader = (PFNGLCREATESHADERPROC)glXGetProcAddressARB((const GLubyte *)"glCreateShader");
        PFNGLSHADERSOURCEPROC shaderSource = (PFNGLSHADERSOURCEPROC)glXGetProcAddressARB((const GLubyte *)"glShaderSource");
        PFNGLCOMPILESHADERPROC compileShader = (PFNGLCOMPILESHADERPROC)glXGetProcAddressARB((const GLubyte *)"glCompileShader");
        PFNGLCREATEPROGRAMPROC createProgram = (PFNGLCREATEPROGRAMPROC)glXGetProcAddressARB((const GLubyte *)"glCreateProgram");
        PFNGLATTACHSHADERPROC attachShader = (PFNGLATTACHSHADERPROC)glXGetProcAddressARB((const GLubyte *)"glAttachShader");
        PFNGLLINKPROGRAMPROC linkProgram = (PFNGLLINKPROGRAMPROC)glXGetProcAddressARB((const GLubyte *)"glLinkProgram");
        PFNGLGETPROGRAMIVPROC getProgramiv = (PFNGLGETPROGRAMIVPROC)glXGetProcAddressARB((const GLubyte *)"glGetProgramiv");
        PFNGLUSEPROGRAMPROC useProgram = (PFNGLUSEPROGRAMPROC)glXGetProcAddressARB((const GLubyte *)"glUseProgram");
        PFNGLDRAWARRAYSPROC drawArrays = (PFNGLDRAWARRAYSPROC)glXGetProcAddressARB((const GLubyte *)"glDrawArrays");
        PFNGLREADPIXELSPROC readPixels = (PFNGLREADPIXELSPROC)glXGetProcAddressARB((const GLubyte *)"glReadPixels");
        PFNGLVIEWPORTPROC viewport = (PFNGLVIEWPORTPROC)glXGetProcAddressARB((const GLubyte *)"glViewport");
        PFNGLGETERRORPROC getError = (PFNGLGETERRORPROC)glXGetProcAddressARB((const GLubyte *)"glGetError");
        const char *vs = "#version 300 es\n"
                         "void main() { vec2 p[3] = vec2[](vec2(-1,-1), vec2(3,-1), vec2(-1,3));\n"
                         "  gl_Position = vec4(p[gl_VertexID] * vec2(1.0, 0.5) - vec2(0.0, 0.5), 0, 1); }\n";
        const char *fs = "#version 300 es\nprecision mediump float; out vec4 o;\n"
                         "void main() { o = vec4(1, 0, 1, 1); }\n";
        GLuint s1 = createShader(GL_VERTEX_SHADER), s2 = createShader(GL_FRAGMENT_SHADER);
        shaderSource(s1, 1, &vs, NULL);
        shaderSource(s2, 1, &fs, NULL);
        compileShader(s1);
        compileShader(s2);
        GLuint prog = createProgram();
        attachShader(prog, s1);
        attachShader(prog, s2);
        linkProgram(prog);
        GLint linked = 0;
        getProgramiv(prog, GL_LINK_STATUS, &linked);
        CHECK(linked, "ES shaders did not link");
        viewport(0, 0, 200, 150);
        clearColor(0, 0, 0, 1);
        clear(GL_COLOR_BUFFER_BIT);
        useProgram(prog);
        drawArrays(GL_TRIANGLES, 0, 3); /* covers the bottom half */
        unsigned char px[2][4] = { { 0 } };
        readPixels(100, 20, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px[0]);
        readPixels(100, 130, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px[1]);
        CHECK(px[0][0] == 255 && px[0][1] == 0 && px[0][2] == 255, "ES draw: bottom %d %d %d",
              px[0][0], px[0][1], px[0][2]);
        CHECK(px[1][0] == 0 && px[1][1] == 0 && px[1][2] == 0, "ES draw: top %d %d %d", px[1][0],
              px[1][1], px[1][2]);
        CHECK(getError() == GL_NO_ERROR, "ES GL error");
        glXSwapBuffers(dpy, win);
        glXWaitGL();
        XSync(dpy, False);
        img = XGetImage(dpy, win, 0, 0, 200, 150, AllPlanes, ZPixmap);
        if (img) {
            unsigned long bottom = XGetPixel(img, 100, 140) & 0xffffff;
            unsigned long top = XGetPixel(img, 100, 10) & 0xffffff;
            CHECK(bottom == 0xff00ff && top == 0, "ES frame: bottom 0x%lx top 0x%lx", bottom, top);
            XDestroyImage(img);
        }
        CHECK(glXGetProcAddressARB((const GLubyte *)"glEGLImageTargetTexture2DOES") != NULL,
              "no ES extension entry point");
        /* back to the desktop context: desktop behavior again */
        glXMakeCurrent(dpy, win, ctx);
        ver = (const char *)getString(GL_VERSION);
        CHECK(ver && strstr(ver, "Core Profile"), "desktop version after ES: %s", ver);
        glXDestroyContext(dpy, esctx);
    }

    glXMakeCurrent(dpy, None, NULL);
    glXDestroyContext(dpy, ctx);
    XDestroyWindow(dpy, win);
    XCloseDisplay(dpy);
    fprintf(stderr, failures ? "t_glx: %d failure(s)\n" : "t_glx: OK\n", failures);
    return failures ? 1 : 0;
}
