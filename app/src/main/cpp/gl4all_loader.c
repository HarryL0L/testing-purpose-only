#include "gl4all_loader.h"

#include <dlfcn.h>
#include <stdio.h>

struct gl4all_api gl4all;

bool gl4all_load(const char *path, char *err, int err_size)
{
    if (gl4all.GetProcAddress)
        return true; /* already loaded in this process */
    void *h = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        snprintf(err, err_size, "dlopen: %s", dlerror());
        return false;
    }
    struct gl4all_api api;
#define SYM(field, name)                                                         \
    do {                                                                         \
        *(void **)&api.field = dlsym(h, name);                                   \
        if (!api.field) {                                                        \
            snprintf(err, err_size, "%s is missing %s (GL4ALL 0.1.8 or newer needed)", path, name); \
            dlclose(h);                                                          \
            return false;                                                        \
        }                                                                        \
    } while (0)
    SYM(CreateContext, "gl4allCreateContext");
    SYM(DestroyContext, "gl4allDestroyContext");
    SYM(CreateWindowSurface, "gl4allCreateWindowSurface");
    SYM(SetSurfaceWindow, "gl4allSetSurfaceWindow");
    SYM(DestroySurface, "gl4allDestroySurface");
    SYM(SwapBuffers, "gl4allSwapBuffers");
    SYM(SwapInterval, "gl4allSwapInterval");
    SYM(MakeCurrent, "gl4allMakeCurrent");
    SYM(GetVersion, "gl4allGetVersion");
    SYM(GetProcAddress, "gl4allGetProcAddress");
#undef SYM
    gl4all = api;
    return true;
}
