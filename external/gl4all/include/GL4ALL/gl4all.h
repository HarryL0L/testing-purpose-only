/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* GL4ALL native API: window-system independent contexts, offscreen surfaces and
 * Android window surfaces.
 *
 * GLX applications do not need this header; it is meant for headless rendering,
 * tests, Android apps and for embedding GL4ALL in other window-system bindings. */
#ifndef GL4ALL_H
#define GL4ALL_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct GL4ALLcontext GL4ALLcontext;
typedef struct GL4ALLsurface GL4ALLsurface;

/* Context flags (same values as GL_CONTEXT_FLAG_*_BIT). */
#define GL4ALL_CONTEXT_DEBUG_BIT 0x2
#define GL4ALL_CONTEXT_FORWARD_COMPATIBLE_BIT 0x1
/* GL4ALL-specific: a compatibility-profile context (fixed function, display lists) */
#define GL4ALL_CONTEXT_COMPATIBILITY_BIT 0x100

/* Surface attribute bits */
#define GL4ALL_SURFACE_ALPHA 0x1
#define GL4ALL_SURFACE_DEPTH 0x2
#define GL4ALL_SURFACE_STENCIL 0x4
#define GL4ALL_SURFACE_DOUBLEBUFFER 0x8
#define GL4ALL_SURFACE_SRGB 0x10

/* Creates an OpenGL core-profile (or, with GL4ALL_CONTEXT_COMPATIBILITY_BIT,
 * compatibility-profile) context. Returns NULL if the requested
 * version exceeds what the driver can provide (see gl4allGetVersion). */
GL4ALLcontext *gl4allCreateContext(int major, int minor, int flags, GL4ALLcontext *share);
void gl4allDestroyContext(GL4ALLcontext *ctx);

GL4ALLsurface *gl4allCreateSurface(int width, int height, int samples, unsigned attribs);
void gl4allResizeSurface(GL4ALLsurface *surface, int width, int height);
void gl4allDestroySurface(GL4ALLsurface *surface);

/* Android: a double-buffered surface presenting into an ANativeWindow (from
 * ANativeWindow_fromSurface, a NativeActivity, AImageReader_getWindow, ...). It
 * takes a reference on the window; its size follows the window. Returns NULL if
 * the driver cannot render into windows. Must not be used while the same window
 * has another EGL surface (e.g. the app's own GLES rendering) connected. */
GL4ALLsurface *gl4allCreateWindowSurface(void *native_window, int samples, unsigned attribs);

/* Moves a window surface to another ANativeWindow, or detaches it (NULL): call with
 * NULL from SurfaceHolder.Callback.surfaceDestroyed (any thread, also while the
 * render thread is rendering) and with the new window from surfaceCreated. While
 * detached, rendering continues and gl4allSwapBuffers drops the frames. Returns 1
 * on success. */
int gl4allSetSurfaceWindow(GL4ALLsurface *surface, void *native_window);

/* Presents the frame rendered into a window surface (no-op for offscreen
 * surfaces). The surface must be current to the calling thread. Returns 1 on
 * success. */
int gl4allSwapBuffers(GL4ALLsurface *surface);

/* Minimum number of display refreshes between presented frames (default 1, vsync;
 * 0 = unthrottled). vblank_mode / GL4ALL_SWAP_INTERVAL override it as for GLX. */
int gl4allSwapInterval(GL4ALLsurface *surface, int interval);

/* Binds ctx with draw/read surfaces to the calling thread (NULLs to release). */
int gl4allMakeCurrent(GL4ALLcontext *ctx, GL4ALLsurface *draw, GL4ALLsurface *read);
GL4ALLcontext *gl4allGetCurrentContext(void);

/* Copies the surface color buffer into rgba (top-down rows, 4 bytes/pixel).
 * Requires a current context. Returns 1 on success. */
int gl4allReadSurface(GL4ALLsurface *surface, void *rgba, int stride);

/* Highest desktop GL version this device supports (initializes the driver). */
int gl4allGetVersion(int *major, int *minor);

void *gl4allGetProcAddress(const char *name);

#ifdef __cplusplus
}
#endif

#endif
