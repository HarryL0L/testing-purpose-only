/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* gl4all-info: prints what GL4ALL provides on this device (no X server needed).
 *   gl4all-info [-v]     GL4ALL's version and limits (-v: extensions, more limits)
 *   gl4all-info --driver the device's own OpenGL ES driver (version, limits,
 *                        extensions), queried directly */
#include <GL/glcorearb.h>
#include <GL4ALL/gl4all.h>

#include <dlfcn.h>
#include <stdio.h>
#include <string.h>

/* minimal EGL/ES declarations for querying the system driver directly */
typedef void *EGLDisplay, *EGLConfig, *EGLContext, *EGLSurface;
typedef int EGLint;
#define EGL_DEFAULT_DISPLAY ((void *)0)
#define EGL_VENDOR 0x3053
#define EGL_EXTENSIONS 0x3055
#define EGL_RENDERABLE_TYPE 0x3040
#define EGL_OPENGL_ES3_BIT 0x0040
#define EGL_SURFACE_TYPE 0x3033
#define EGL_PBUFFER_BIT 0x0001
#define EGL_WIDTH 0x3057
#define EGL_HEIGHT 0x3056
#define EGL_NONE 0x3038
#define EGL_CONTEXT_MAJOR_VERSION 0x3098
#define EGL_CONTEXT_MINOR_VERSION 0x30FB
#define EGL_OPENGL_ES_API 0x30A0

static int driver_info(void)
{
    void *e = dlopen("/system/lib64/libEGL.so", RTLD_NOW | RTLD_LOCAL);
    void *g = dlopen("/system/lib64/libGLESv3.so", RTLD_NOW | RTLD_LOCAL);
    if (!e || !g) {
        printf("system OpenGL ES driver: not found in /system/lib64\n");
        return 1;
    }
    EGLDisplay (*getDisplay)(void *) = dlsym(e, "eglGetDisplay");
    int (*initialize)(EGLDisplay, EGLint *, EGLint *) = dlsym(e, "eglInitialize");
    int (*chooseConfig)(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *) =
        dlsym(e, "eglChooseConfig");
    int (*bindAPI)(unsigned) = dlsym(e, "eglBindAPI");
    EGLContext (*createContext)(EGLDisplay, EGLConfig, EGLContext, const EGLint *) =
        dlsym(e, "eglCreateContext");
    EGLSurface (*createPbuffer)(EGLDisplay, EGLConfig, const EGLint *) =
        dlsym(e, "eglCreatePbufferSurface");
    int (*makeCurrent)(EGLDisplay, EGLSurface, EGLSurface, EGLContext) = dlsym(e, "eglMakeCurrent");
    const char *(*queryString)(EGLDisplay, EGLint) = dlsym(e, "eglQueryString");
    const GLubyte *(*getString)(GLenum) = dlsym(g, "glGetString");
    const GLubyte *(*getStringi)(GLenum, GLuint) = dlsym(g, "glGetStringi");
    void (*getIntegerv)(GLenum, GLint *) = dlsym(g, "glGetIntegerv");
    void (*getIntegeri)(GLenum, GLuint, GLint *) = dlsym(g, "glGetIntegeri_v");
    EGLDisplay d = getDisplay(EGL_DEFAULT_DISPLAY);
    EGLint ma = 0, mi = 0;
    if (!initialize(d, &ma, &mi)) {
        printf("system EGL: cannot initialize\n");
        return 1;
    }
    printf("EGL %d.%d, vendor %s\nEGL extensions: %s\n", ma, mi, queryString(d, EGL_VENDOR),
           queryString(d, EGL_EXTENSIONS));
    const EGLint ca[] = { EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
                          EGL_NONE };
    EGLConfig cfg;
    EGLint n = 0;
    chooseConfig(d, ca, &cfg, 1, &n);
    bindAPI(EGL_OPENGL_ES_API);
    EGLContext ctx = 0;
    for (int minor = 2; minor >= 0 && !ctx; minor--) {
        const EGLint xa[] = { EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, minor,
                              EGL_NONE };
        ctx = n ? createContext(d, cfg, 0, xa) : 0;
    }
    const EGLint pa[] = { EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE };
    EGLSurface s = ctx ? createPbuffer(d, cfg, pa) : 0;
    if (!ctx || !makeCurrent(d, s, s, ctx)) {
        printf("system OpenGL ES 3 context: unavailable\n");
        return 1;
    }
    printf("ES vendor:   %s\nES renderer: %s\nES version:  %s\nESSL:        %s\n", getString(GL_VENDOR),
           getString(GL_RENDERER), getString(GL_VERSION), getString(GL_SHADING_LANGUAGE_VERSION));
    static const struct { GLenum e; const char *name; } lim[] = {
        { GL_MAX_TEXTURE_SIZE, "MAX_TEXTURE_SIZE" },
        { GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS, "MAX_COMPUTE_WORK_GROUP_INVOCATIONS" },
        { GL_MAX_COMPUTE_SHARED_MEMORY_SIZE, "MAX_COMPUTE_SHARED_MEMORY_SIZE" },
        { GL_MAX_IMAGE_UNITS, "MAX_IMAGE_UNITS" },
        { GL_MAX_FRAGMENT_IMAGE_UNIFORMS, "MAX_FRAGMENT_IMAGE_UNIFORMS" },
        { GL_MAX_COMPUTE_IMAGE_UNIFORMS, "MAX_COMPUTE_IMAGE_UNIFORMS" },
        { GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS, "MAX_VERTEX_SHADER_STORAGE_BLOCKS" },
        { GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS, "MAX_FRAGMENT_SHADER_STORAGE_BLOCKS" },
        { GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, "MAX_COMBINED_TEXTURE_IMAGE_UNITS" },
        { GL_MAX_TEXTURE_BUFFER_SIZE, "MAX_TEXTURE_BUFFER_SIZE" },
        { GL_MAX_UNIFORM_BLOCK_SIZE, "MAX_UNIFORM_BLOCK_SIZE" },
        { GL_MAX_SAMPLES, "MAX_SAMPLES" },
    };
    printf("ES limits:\n");
    for (unsigned i = 0; i < sizeof(lim) / sizeof(lim[0]); i++) {
        GLint v = -1;
        getIntegerv(lim[i].e, &v);
        printf("    %-40s %d\n", lim[i].name, v);
    }
    GLint wg[3] = { -1, -1, -1 };
    for (int i = 0; i < 3 && getIntegeri; i++)
        getIntegeri(GL_MAX_COMPUTE_WORK_GROUP_SIZE, i, &wg[i]);
    printf("    %-40s %d %d %d\n", "MAX_COMPUTE_WORK_GROUP_SIZE", wg[0], wg[1], wg[2]);
    GLint ne = 0;
    getIntegerv(GL_NUM_EXTENSIONS, &ne);
    printf("ES extensions: %d\n", ne);
    for (GLint i = 0; i < ne; i++)
        printf("    %s\n", getStringi(GL_EXTENSIONS, i));
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--driver") == 0)
        return driver_info();
    int verbose = argc > 1 && strcmp(argv[1], "-v") == 0;
    int major = 0, minor = 0;
    if (!gl4allGetVersion(&major, &minor)) {
        fprintf(stderr, "gl4all-info: cannot initialize the system OpenGL ES driver\n");
        return 1;
    }
    GL4ALLcontext *ctx = gl4allCreateContext(major, minor, 0, NULL);
    GL4ALLsurface *s = gl4allCreateSurface(16, 16, 0, GL4ALL_SURFACE_ALPHA | GL4ALL_SURFACE_DEPTH);
    if (!ctx || !gl4allMakeCurrent(ctx, s, s)) {
        fprintf(stderr, "gl4all-info: cannot create a context\n");
        return 1;
    }
    PFNGLGETSTRINGPROC getString = (PFNGLGETSTRINGPROC)gl4allGetProcAddress("glGetString");
    PFNGLGETSTRINGIPROC getStringi = (PFNGLGETSTRINGIPROC)gl4allGetProcAddress("glGetStringi");
    PFNGLGETINTEGERVPROC getIntegerv = (PFNGLGETINTEGERVPROC)gl4allGetProcAddress("glGetIntegerv");
    printf("OpenGL vendor:   %s\n", getString(GL_VENDOR));
    printf("OpenGL renderer: %s\n", getString(GL_RENDERER));
    printf("OpenGL version:  %s\n", getString(GL_VERSION));
    printf("GLSL version:    %s\n", getString(GL_SHADING_LANGUAGE_VERSION));
    GLint n = 0, v = 0;
    getIntegerv(GL_NUM_EXTENSIONS, &n);
    printf("Extensions:      %d\n", n);
    if (verbose)
        for (GLint i = 0; i < n; i++)
            printf("    %s\n", getStringi(GL_EXTENSIONS, i));
    static const struct { GLenum e; const char *name; } limits[] = {
        { GL_MAX_TEXTURE_SIZE, "GL_MAX_TEXTURE_SIZE" },
        { GL_MAX_SAMPLES, "GL_MAX_SAMPLES" },
        { GL_MAX_DRAW_BUFFERS, "GL_MAX_DRAW_BUFFERS" },
        { GL_MAX_VERTEX_ATTRIBS, "GL_MAX_VERTEX_ATTRIBS" },
        { GL_MAX_UNIFORM_BUFFER_BINDINGS, "GL_MAX_UNIFORM_BUFFER_BINDINGS" },
        { GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS, "GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS" },
        { GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS, "GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS" },
        { GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, "GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS" },
        { GL_MAX_COMPUTE_SHARED_MEMORY_SIZE, "GL_MAX_COMPUTE_SHARED_MEMORY_SIZE" },
        { GL_MAX_CLIP_DISTANCES, "GL_MAX_CLIP_DISTANCES" },
        { GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS, "GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS" },
        { GL_MAX_IMAGE_UNITS, "GL_MAX_IMAGE_UNITS" },
        { GL_MAX_FRAGMENT_IMAGE_UNIFORMS, "GL_MAX_FRAGMENT_IMAGE_UNIFORMS" },
        { GL_MAX_VIEWPORTS, "GL_MAX_VIEWPORTS" },
        { GL_MAX_TEXTURE_BUFFER_SIZE, "GL_MAX_TEXTURE_BUFFER_SIZE" },
    };
    printf("Limits:\n");
    for (unsigned i = 0; i < sizeof(limits) / sizeof(limits[0]); i++) {
        getIntegerv(limits[i].e, &v);
        printf("    %-40s %d\n", limits[i].name, v);
    }
    gl4allMakeCurrent(NULL, NULL, NULL);
    gl4allDestroyContext(ctx);
    gl4allDestroySurface(s);
    return 0;
}
