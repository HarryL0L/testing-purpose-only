/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Wayland platform for GL4ALL's EGL (EGL_KHR_platform_wayland): presents
 * window surfaces (wl_egl_window) through wl_shm buffers. */
#ifndef GL4A_EGL_WAYLAND_H
#define GL4A_EGL_WAYLAND_H

#include "gl4a_internal.h"

struct gl4a_wl_display;
struct gl4a_wl_window;

/* true if native is a struct wl_display * */
bool gl4a_wl_is_display(void *native);

/* NULL native: connects to $WAYLAND_DISPLAY */
struct gl4a_wl_display *gl4a_wl_display_open(void *native);
void gl4a_wl_display_close(struct gl4a_wl_display *wd);

/* win is a struct wl_egl_window *; returns NULL if it is not usable */
struct gl4a_wl_window *gl4a_wl_window_create(struct gl4a_wl_display *wd, void *win, bool alpha);
void gl4a_wl_window_destroy(struct gl4a_wl_window *ww);
/* current size of the native window; false once the application destroyed it */
bool gl4a_wl_window_size(struct gl4a_wl_window *ww, int *w, int *h);
/* reads the surface into a shm buffer and commits it; with interval > 0 first
 * waits for the compositor's frame callback of the previous frame */
bool gl4a_wl_window_present(struct gl4a_wl_window *ww, struct gl4a_context *ctx,
                            struct gl4a_surface *s, int interval);

#endif
