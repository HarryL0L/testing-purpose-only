/* Run-time binding to libgl4all.so (GL4ALL's native API). */
#ifndef GL4ALL_LOADER_H
#define GL4ALL_LOADER_H

#include <GL4ALL/gl4all.h>
#include <stdbool.h>

struct gl4all_api {
    GL4ALLcontext *(*CreateContext)(int major, int minor, int flags, GL4ALLcontext *share);
    void (*DestroyContext)(GL4ALLcontext *ctx);
    GL4ALLsurface *(*CreateWindowSurface)(void *native_window, int samples, unsigned attribs);
    int (*SetSurfaceWindow)(GL4ALLsurface *surface, void *native_window);
    void (*DestroySurface)(GL4ALLsurface *surface);
    int (*SwapBuffers)(GL4ALLsurface *surface);
    int (*SwapInterval)(GL4ALLsurface *surface, int interval);
    int (*MakeCurrent)(GL4ALLcontext *ctx, GL4ALLsurface *draw, GL4ALLsurface *read);
    int (*GetVersion)(int *major, int *minor);
    void *(*GetProcAddress)(const char *name);
};

extern struct gl4all_api gl4all;

/* Loads the library at path; on failure returns false and fills err. */
bool gl4all_load(const char *path, char *err, int err_size);

#endif
