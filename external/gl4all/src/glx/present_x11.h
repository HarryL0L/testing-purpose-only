/* SPDX-License-Identifier: LGPL-3.0-or-later */
#pragma once

#include "gl4a_internal.h"

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#ifdef GL4ALL_HAVE_XSHM
#include <X11/extensions/XShm.h>
#endif

struct gl4a_x11_present {
    Display *dpy;
    Drawable target;
    Visual *visual;
    int depth;
    GC gc;
    XImage *img;
    int w, h;
    bool use_shm;
#ifdef GL4ALL_HAVE_XSHM
    XShmSegmentInfo shm;
#endif
};

void gl4a_x11_present_init(struct gl4a_x11_present *p, Display *dpy, Drawable target,
                           Visual *visual, int depth);
void gl4a_x11_present_frame(struct gl4a_x11_present *p, struct gl4a_context *ctx,
                            struct gl4a_surface *s);
void gl4a_x11_present_fini(struct gl4a_x11_present *p);
