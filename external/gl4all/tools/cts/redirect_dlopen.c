/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* LD_PRELOAD helper for running Khronos VK-GL-CTS (glcts) on GL4ALL.
 *
 * GL4ALL's backend loads /system/lib64/libEGL.so, whose SONAME is "libEGL.so".
 * Once it is loaded, Android's linker answers dlopen("libEGL.so") with that
 * library by SONAME match, not with Termux's glvnd libEGL.so -> libEGL.so.1, so
 * a program that reopens the library for a later context suddenly talks to
 * Android's EGL. glcts does exactly that, so ask for the glvnd SONAMEs instead. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <string.h>

void *dlopen(const char *name, int flags)
{
    static void *(*real)(const char *, int);
    if (!real)
        real = (void *(*)(const char *, int))dlsym(RTLD_NEXT, "dlopen");
    if (name && !strcmp(name, "libEGL.so"))
        name = "libEGL.so.1";
    else if (name && !strcmp(name, "libGLESv2.so"))
        name = "libGLESv2.so.2";
    return real(name, flags);
}
