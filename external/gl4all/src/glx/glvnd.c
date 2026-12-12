/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* glvnd GLX vendor interface: lets Termux's stock libGL/libGLX (glvnd) load
 * GL4ALL as "libGLX_gl4all.so.0" (select it with __GLX_VENDOR_LIBRARY_NAME=gl4all).
 *
 * The structures mirror glvnd's libglxabi.h (vendor ABI 1.x); they are declared
 * here with opaque types to avoid depending on any implementation's GL headers. */
#include "gl4a_internal.h"
#include "glx_defs.h"

#include <string.h>

#define EXPORT __attribute__((visibility("default")))

typedef struct gl4a_glvnd_vendor vendor_t; /* __GLXvendorInfo, opaque */
typedef void (*ext_fn)(void);

struct glx_exports { /* __GLXapiExports */
    vendor_t *(*getDynDispatch)(Display *dpy, const int screen);
    vendor_t *(*getCurrentDynDispatch)(void);
    ext_fn (*fetchDispatchEntry)(vendor_t *dyn, int index);
    GLXContext (*getCurrentContext)(void);
    int (*addVendorContextMapping)(Display *dpy, GLXContext ctx, vendor_t *vendor);
    void (*removeVendorContextMapping)(Display *dpy, GLXContext ctx);
    vendor_t *(*vendorFromContext)(GLXContext ctx);
    int (*addVendorFBConfigMapping)(Display *dpy, GLXFBConfig config, vendor_t *vendor);
    void (*removeVendorFBConfigMapping)(Display *dpy, GLXFBConfig config);
    vendor_t *(*vendorFromFBConfig)(Display *dpy, GLXFBConfig config);
    int (*addVendorDrawableMapping)(Display *dpy, GLXDrawable d, vendor_t *vendor);
    void (*removeVendorDrawableMapping)(Display *dpy, GLXDrawable d);
    vendor_t *(*vendorFromDrawable)(Display *dpy, GLXDrawable d);
};

struct glx_imports { /* __GLXapiImports */
    Bool (*isScreenSupported)(Display *dpy, int screen);
    void *(*getProcAddress)(const GLubyte *name);
    void *(*getDispatchAddress)(const GLubyte *name);
    void (*setDispatchIndex)(const GLubyte *name, int index);
    Bool (*notifyError)(Display *dpy, unsigned char error, XID resid, unsigned char opcode,
                        Bool coreX11error);
    GLboolean (*isPatchSupported)(int type, int stubSize);
    GLboolean (*initiatePatch)(int type, int stubSize, void *lookupStubOffset);
    void (*releasePatch)(void);
    void (*patchThreadAttach)(void);
};

#define GLX_VENDOR_ABI_MAJOR 1u

static const struct glx_exports *exports;

/* GL4ALL's real GLX functions (glx.c). */
extern void (*glXGetProcAddressARB(const GLubyte *name))(void);
extern GLXContext glXCreateContextAttribsARB(Display *, GLXFBConfig, GLXContext, Bool, const int *);
extern void glXSwapIntervalEXT(Display *, GLXDrawable, int);
extern int glXSwapIntervalMESA(unsigned int);
extern int glXGetSwapIntervalMESA(void);
extern int glXSwapIntervalSGI(int);
extern Bool glXQueryCurrentRendererIntegerMESA(int, unsigned int *);
extern const char *glXQueryCurrentRendererStringMESA(int);
extern Bool glXQueryRendererIntegerMESA(Display *, int, int, int, unsigned int *);
extern const char *glXQueryRendererStringMESA(Display *, int, int, int);
extern GLXContextID glXGetContextIDEXT(const GLXContext);

/* ------------------------------------------------------------ dispatch stubs
 * glvnd dispatches GLX 1.4 itself; extension functions need vendor-provided
 * stubs that find the owning vendor and call through its dispatch table. */

enum {
    D_CREATE_CONTEXT_ATTRIBS, D_SWAP_INTERVAL_EXT, D_SWAP_INTERVAL_MESA, D_GET_SWAP_INTERVAL_MESA,
    D_SWAP_INTERVAL_SGI, D_QUERY_CUR_RENDERER_INT, D_QUERY_CUR_RENDERER_STR, D_QUERY_RENDERER_INT,
    D_QUERY_RENDERER_STR, D_GET_CONTEXT_ID, D_COUNT
};
static const char *const dispatch_names[D_COUNT] = {
    "glXCreateContextAttribsARB", "glXSwapIntervalEXT", "glXSwapIntervalMESA",
    "glXGetSwapIntervalMESA", "glXSwapIntervalSGI", "glXQueryCurrentRendererIntegerMESA",
    "glXQueryCurrentRendererStringMESA", "glXQueryRendererIntegerMESA",
    "glXQueryRendererStringMESA", "glXGetContextIDEXT",
};
static int dispatch_index[D_COUNT] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };

static ext_fn fetch(vendor_t *v, int which)
{
    if (!v || dispatch_index[which] < 0)
        return NULL;
    return exports->fetchDispatchEntry(v, dispatch_index[which]);
}

static GLXContext stub_CreateContextAttribsARB(Display *dpy, GLXFBConfig config,
                                               GLXContext share, Bool direct,
                                               const int *attribs)
{
    vendor_t *v = config ? exports->vendorFromFBConfig(dpy, config)
                         : exports->getDynDispatch(dpy, DefaultScreen(dpy));
    __typeof__(&glXCreateContextAttribsARB) fn =
        (__typeof__(&glXCreateContextAttribsARB))fetch(v, D_CREATE_CONTEXT_ATTRIBS);
    if (!fn)
        return NULL;
    GLXContext ctx = fn(dpy, config, share, direct, attribs);
    if (ctx && exports->addVendorContextMapping(dpy, ctx, v) != 0)
        return NULL;
    return ctx;
}

static void stub_SwapIntervalEXT(Display *dpy, GLXDrawable d, int interval)
{
    __typeof__(&glXSwapIntervalEXT) fn = (__typeof__(&glXSwapIntervalEXT))fetch(
        exports->vendorFromDrawable(dpy, d), D_SWAP_INTERVAL_EXT);
    if (fn)
        fn(dpy, d, interval);
}

#define CURRENT_STUB(name, which, ret, err, params, args)                              \
    static ret stub_##name params                                                      \
    {                                                                                  \
        __typeof__(&glX##name) fn =                                                    \
            (__typeof__(&glX##name))fetch(exports->getCurrentDynDispatch(), which);    \
        return fn ? fn args : err;                                                     \
    }
CURRENT_STUB(SwapIntervalMESA, D_SWAP_INTERVAL_MESA, int, GLX_BAD_CONTEXT, (unsigned int i), (i))
CURRENT_STUB(GetSwapIntervalMESA, D_GET_SWAP_INTERVAL_MESA, int, 0, (void), ())
CURRENT_STUB(SwapIntervalSGI, D_SWAP_INTERVAL_SGI, int, GLX_BAD_CONTEXT, (int i), (i))
CURRENT_STUB(QueryCurrentRendererIntegerMESA, D_QUERY_CUR_RENDERER_INT, Bool, False,
             (int a, unsigned int *v), (a, v))
CURRENT_STUB(QueryCurrentRendererStringMESA, D_QUERY_CUR_RENDERER_STR, const char *, NULL,
             (int a), (a))

static Bool stub_QueryRendererIntegerMESA(Display *dpy, int screen, int renderer, int attr,
                                          unsigned int *value)
{
    __typeof__(&glXQueryRendererIntegerMESA) fn = (__typeof__(&glXQueryRendererIntegerMESA))fetch(
        exports->getDynDispatch(dpy, screen), D_QUERY_RENDERER_INT);
    return fn ? fn(dpy, screen, renderer, attr, value) : False;
}

static const char *stub_QueryRendererStringMESA(Display *dpy, int screen, int renderer, int attr)
{
    __typeof__(&glXQueryRendererStringMESA) fn = (__typeof__(&glXQueryRendererStringMESA))fetch(
        exports->getDynDispatch(dpy, screen), D_QUERY_RENDERER_STR);
    return fn ? fn(dpy, screen, renderer, attr) : NULL;
}

static GLXContextID stub_GetContextIDEXT(const GLXContext ctx)
{
    __typeof__(&glXGetContextIDEXT) fn =
        (__typeof__(&glXGetContextIDEXT))fetch(exports->vendorFromContext(ctx), D_GET_CONTEXT_ID);
    return fn ? fn(ctx) : None;
}

static void *const dispatch_stubs[D_COUNT] = {
    (void *)stub_CreateContextAttribsARB, (void *)stub_SwapIntervalEXT,
    (void *)stub_SwapIntervalMESA, (void *)stub_GetSwapIntervalMESA,
    (void *)stub_SwapIntervalSGI, (void *)stub_QueryCurrentRendererIntegerMESA,
    (void *)stub_QueryCurrentRendererStringMESA, (void *)stub_QueryRendererIntegerMESA,
    (void *)stub_QueryRendererStringMESA, (void *)stub_GetContextIDEXT,
};

/* ------------------------------------------------------------ imports */

static Bool is_screen_supported(Display *dpy, int screen)
{
    return gl4a_driver_init();
}

static void *get_proc_address(const GLubyte *name)
{
    return (void *)glXGetProcAddressARB(name);
}

static void *get_dispatch_address(const GLubyte *name)
{
    for (int i = 0; i < D_COUNT; i++)
        if (strcmp((const char *)name, dispatch_names[i]) == 0)
            return dispatch_stubs[i];
    return NULL;
}

static void set_dispatch_index(const GLubyte *name, int index)
{
    for (int i = 0; i < D_COUNT; i++)
        if (strcmp((const char *)name, dispatch_names[i]) == 0)
            dispatch_index[i] = index;
}

EXPORT Bool __glx_Main(uint32_t version, const struct glx_exports *e, vendor_t *vendor,
                       struct glx_imports *imports)
{
    if ((version >> 16) != GLX_VENDOR_ABI_MAJOR) {
        GL4A_ERROR("glvnd vendor ABI %u.%u is not supported", version >> 16, version & 0xffff);
        return False;
    }
    exports = e;
    imports->isScreenSupported = is_screen_supported;
    imports->getProcAddress = get_proc_address;
    imports->getDispatchAddress = get_dispatch_address;
    imports->setDispatchIndex = set_dispatch_index;
    return True;
}
