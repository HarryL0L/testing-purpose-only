/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Measures glXSwapBuffers throughput (clear + swap) at a given window size.
 * usage: bench_swap [width height frames] */
#include <GL/glcorearb.h>
#include <X11/Xlib.h>
#include "../src/glx/glx_defs.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

extern GLXFBConfig *glXChooseFBConfig(Display *, int, const int *, int *);
extern XVisualInfo *glXGetVisualFromFBConfig(Display *, GLXFBConfig);
extern GLXContext glXCreateContextAttribsARB(Display *, GLXFBConfig, GLXContext, Bool, const int *);
extern Bool glXMakeCurrent(Display *, GLXDrawable, GLXContext);
extern void glXSwapBuffers(Display *, GLXDrawable);
extern void glXSwapIntervalEXT(Display *, GLXDrawable, int);
GLAPI void APIENTRY glClearColor(GLfloat, GLfloat, GLfloat, GLfloat);
GLAPI void APIENTRY glClear(GLbitfield);
GLAPI void APIENTRY glFinish(void);

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

int main(int argc, char **argv)
{
    int w = argc > 2 ? atoi(argv[1]) : 1920, h = argc > 2 ? atoi(argv[2]) : 1080;
    int frames = argc > 3 ? atoi(argv[3]) : 200;
    Display *dpy = XOpenDisplay(NULL);
    if (!dpy)
        return 77;
    int attrs[] = { GLX_DOUBLEBUFFER, True, GLX_DEPTH_SIZE, 24, None }, n;
    GLXFBConfig *cfg = glXChooseFBConfig(dpy, DefaultScreen(dpy), attrs, &n);
    XVisualInfo *vi = glXGetVisualFromFBConfig(dpy, cfg[0]);
    XSetWindowAttributes swa = { 0 };
    swa.colormap = XCreateColormap(dpy, RootWindow(dpy, vi->screen), vi->visual, AllocNone);
    Window win = XCreateWindow(dpy, RootWindow(dpy, vi->screen), 0, 0, w, h, 0, vi->depth,
                               InputOutput, vi->visual, CWColormap, &swa);
    XMapWindow(dpy, win);
    int cattrs[] = { GLX_CONTEXT_MAJOR_VERSION_ARB, 3, GLX_CONTEXT_MINOR_VERSION_ARB, 3, None };
    GLXContext ctx = glXCreateContextAttribsARB(dpy, cfg[0], NULL, True, cattrs);
    glXMakeCurrent(dpy, win, ctx);
    glXSwapIntervalEXT(dpy, win, 0);
    for (int i = 0; i < 10; i++) {
        glClear(GL_COLOR_BUFFER_BIT);
        glXSwapBuffers(dpy, win);
    }
    glFinish();
    double t0 = now();
    for (int i = 0; i < frames; i++) {
        glClearColor((i & 1) ? 1.f : 0.f, 0.5f, 0.f, 1.f);
        glClear(GL_COLOR_BUFFER_BIT);
        glXSwapBuffers(dpy, win);
    }
    glFinish();
    XSync(dpy, False);
    double dt = now() - t0;
    printf("%dx%d: %.1f fps (%.2f ms/frame)\n", w, h, frames / dt, dt * 1000 / frames);
    return 0;
}
