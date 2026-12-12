/* SPDX-License-Identifier: LGPL-3.0-or-later */
#include "harness.h"

#include <stdlib.h>
#include <string.h>

int t_failures;
int t_context_flags;

#ifdef T_PORTABLE
/* Any OpenGL implementation: contexts through EGL (glvnd picks the vendor), GL calls
 * through libOpenGL. Used by the gl4all-tests package. */
#include <EGL/egl.h>
#include <EGL/eglext.h>

static EGLDisplay dpy = EGL_NO_DISPLAY;
static EGLContext ectx = EGL_NO_CONTEXT;
static EGLSurface esurf = EGL_NO_SURFACE;

void t_init(int major, int minor, int w, int h)
{
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_platform =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    const char *client = eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);
    if (get_platform && client && strstr(client, "EGL_MESA_platform_surfaceless"))
        dpy = get_platform(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, NULL, NULL)) {
        dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, NULL, NULL)) {
            fprintf(stderr, "no EGL display\n");
            exit(77);
        }
    }
    if (!eglBindAPI(EGL_OPENGL_API)) {
        fprintf(stderr, "EGL implementation has no desktop OpenGL\n");
        exit(77);
    }
    const EGLint cfg_attrs[] = { EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                                 EGL_RENDERABLE_TYPE, EGL_OPENGL_BIT,
                                 EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
                                 EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8,
                                 EGL_NONE };
    EGLConfig cfg;
    EGLint n = 0;
    if (!eglChooseConfig(dpy, cfg_attrs, &cfg, 1, &n) || n < 1) {
        fprintf(stderr, "no RGBA8/D24S8 pbuffer EGLConfig for desktop OpenGL\n");
        exit(77);
    }
    const EGLint surf_attrs[] = { EGL_WIDTH, w, EGL_HEIGHT, h, EGL_NONE };
    esurf = eglCreatePbufferSurface(dpy, cfg, surf_attrs);
    bool compat = t_context_flags & GL4ALL_CONTEXT_COMPATIBILITY_BIT;
    const EGLint ctx_attrs[] = {
        EGL_CONTEXT_MAJOR_VERSION, major, EGL_CONTEXT_MINOR_VERSION, minor,
        EGL_CONTEXT_OPENGL_PROFILE_MASK,
        compat ? EGL_CONTEXT_OPENGL_COMPATIBILITY_PROFILE_BIT : EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,
        EGL_CONTEXT_OPENGL_DEBUG, EGL_TRUE, EGL_NONE };
    ectx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attrs);
    if (ectx == EGL_NO_CONTEXT || esurf == EGL_NO_SURFACE) {
        fprintf(stderr, "cannot create an OpenGL %d.%d %s context (EGL error 0x%x)\n", major,
                minor, compat ? "compatibility" : "core", eglGetError());
        exit(77);
    }
    if (!eglMakeCurrent(dpy, esurf, esurf, ectx)) {
        fprintf(stderr, "make current failed\n");
        exit(1);
    }
    fprintf(stderr, "testing: %s / %s\n", (const char *)glGetString(GL_RENDERER),
            (const char *)glGetString(GL_VERSION));
}

void t_finish(void)
{
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    eglDestroySurface(dpy, esurf);
    eglDestroyContext(dpy, ectx);
    eglTerminate(dpy);
}

void (*t_proc(const char *name))(void)
{
    return (void (*)(void))eglGetProcAddress(name);
}
#else
static GL4ALLcontext *ctx;
static GL4ALLsurface *surf;

void t_init(int major, int minor, int w, int h)
{
    ctx = gl4allCreateContext(major, minor, GL4ALL_CONTEXT_DEBUG_BIT | t_context_flags, NULL);
    if (!ctx) {
        fprintf(stderr, "cannot create GL %d.%d context\n", major, minor);
        exit(77);
    }
    surf = gl4allCreateSurface(w, h, 0, GL4ALL_SURFACE_ALPHA | GL4ALL_SURFACE_DEPTH |
                                             GL4ALL_SURFACE_STENCIL | GL4ALL_SURFACE_DOUBLEBUFFER);
    if (!gl4allMakeCurrent(ctx, surf, surf)) {
        fprintf(stderr, "make current failed\n");
        exit(1);
    }
}

void t_finish(void)
{
    gl4allMakeCurrent(NULL, NULL, NULL);
    gl4allDestroySurface(surf);
    gl4allDestroyContext(ctx);
}

void (*t_proc(const char *name))(void)
{
    return (void (*)(void))gl4allGetProcAddress(name);
}
#endif

void t_pixel(int x, int y, unsigned char rgba[4])
{
    glReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
}

int t_near(const unsigned char a[4], int r, int g, int b, int al, int tol)
{
    int e[4] = { r, g, b, al };
    for (int i = 0; i < 4; i++)
        if (e[i] >= 0 && abs((int)a[i] - e[i]) > tol)
            return 0;
    return 1;
}

GLuint t_shader(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetShaderInfoLog(s, sizeof(log), NULL, log);
        fprintf(stderr, "shader compile failed:\n%s\n", log);
        t_failures++;
    }
    return s;
}

bool t_has_extension(const char *name)
{
    GLint n = 0;
    glGetIntegerv(GL_NUM_EXTENSIONS, &n);
    for (GLint i = 0; i < n; i++)
        if (strcmp((const char *)glGetStringi(GL_EXTENSIONS, i), name) == 0)
            return true;
    return false;
}

GLuint t_program(const char *vs, const char *fs)
{
    return t_program3(vs, NULL, fs);
}

GLuint t_program3(const char *vs, const char *gs, const char *fs)
{
    GLuint p = glCreateProgram();
    GLuint v = t_shader(GL_VERTEX_SHADER, vs), f = t_shader(GL_FRAGMENT_SHADER, fs);
    GLuint g = gs ? t_shader(GL_GEOMETRY_SHADER, gs) : 0;
    glAttachShader(p, v);
    if (g)
        glAttachShader(p, g);
    glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[8192];
        glGetProgramInfoLog(p, sizeof(log), NULL, log);
        fprintf(stderr, "program link failed:\n%s\n", log);
        t_failures++;
    }
    glDeleteShader(v);
    glDeleteShader(f);
    if (g)
        glDeleteShader(g);
    return p;
}

int t_report(const char *name)
{
    if (t_failures)
        fprintf(stderr, "%s: %d failure(s)\n", name, t_failures);
    else
        fprintf(stderr, "%s: OK\n", name);
    return t_failures ? 1 : 0;
}
