/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* Android window surfaces (gl4allCreateWindowSurface / gl4allSwapBuffers).
 *
 * An AImageReader supplies a real ANativeWindow (a BufferQueue, as behind a
 * SurfaceView), so presented frames can be read back and checked without an
 * app or a display. */
#include "harness.h"

#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

/* the few AImageReader / AImage entry points used (libmediandk, API 26) */
typedef struct AImageReader AImageReader;
typedef struct AImage AImage;
typedef struct ANativeWindow ANativeWindow;
static int (*reader_new)(int32_t, int32_t, int32_t, uint64_t, int32_t, AImageReader **);
static void (*reader_delete)(AImageReader *);
static int (*reader_window)(AImageReader *, ANativeWindow **);
static int (*reader_latest)(AImageReader *, AImage **);
static void (*image_delete)(AImage *);
static int (*image_data)(const AImage *, int, uint8_t **, int *);
static int (*image_stride)(const AImage *, int, int32_t *);

#define FORMAT_RGBA_8888 1
#define USAGE_CPU_READ_OFTEN 3ull
#define USAGE_GPU_COLOR_OUTPUT (1ull << 9)

static bool load_mediandk(void)
{
    void *h = dlopen("libmediandk.so", RTLD_NOW);
    if (!h)
        return false;
#define SYM(var, name) *(void **)&var = dlsym(h, name)
    SYM(reader_new, "AImageReader_newWithUsage");
    SYM(reader_delete, "AImageReader_delete");
    SYM(reader_window, "AImageReader_getWindow");
    SYM(reader_latest, "AImageReader_acquireLatestImage");
    SYM(image_delete, "AImage_delete");
    SYM(image_data, "AImage_getPlaneData");
    SYM(image_stride, "AImage_getPlaneRowStride");
#undef SYM
    return reader_new && reader_delete && reader_window && reader_latest && image_delete &&
           image_data && image_stride;
}

static AImageReader *reader;

/* toggles the surface's window from another thread, like surfaceDestroyed /
 * surfaceCreated on the UI thread while the render thread keeps going */
struct toggler {
    GL4ALLsurface *surf;
    ANativeWindow *win;
    volatile int stop;
    int toggles;
};
static void *toggle_thread(void *arg)
{
    struct toggler *t = arg;
    while (!t->stop) {
        gl4allSetSurfaceWindow(t->surf, NULL);
        struct timespec ts = { 0, 300 * 1000 };
        nanosleep(&ts, NULL);
        gl4allSetSurfaceWindow(t->surf, t->win);
        nanosleep(&ts, NULL);
        t->toggles++;
    }
    return NULL;
}

/* Fetches the newest presented frame; px(x, y) addresses it top-down. */
static AImage *frame;
static uint8_t *frame_data;
static int32_t frame_stride;
static bool next_frame(void)
{
    if (frame)
        image_delete(frame);
    frame = NULL;
    for (int tries = 0; tries < 200 && !frame; tries++) {
        if (reader_latest(reader, &frame) != 0 || !frame) {
            frame = NULL;
            struct timespec ts = { 0, 5 * 1000 * 1000 };
            nanosleep(&ts, NULL);
        }
    }
    if (!frame)
        return false;
    int len = 0;
    return image_data(frame, 0, &frame_data, &len) == 0 && image_stride(frame, 0, &frame_stride) == 0;
}
static const uint8_t *px(int x, int y_top)
{
    return frame_data + (size_t)y_top * frame_stride + (size_t)x * 4;
}
static bool near(const uint8_t *p, int r, int g, int b, int a)
{
    return abs(p[0] - r) <= 2 && abs(p[1] - g) <= 2 && abs(p[2] - b) <= 2 && abs(p[3] - a) <= 2;
}

int main(void)
{
    if (!load_mediandk()) {
        fprintf(stderr, "no AImageReader (libmediandk); skipping\n");
        return 77;
    }
    const int W = 64, H = 48;
    if (reader_new(W, H, FORMAT_RGBA_8888, USAGE_CPU_READ_OFTEN | USAGE_GPU_COLOR_OUTPUT, 4,
                   &reader) != 0) {
        fprintf(stderr, "AImageReader unavailable; skipping\n");
        return 77;
    }
    ANativeWindow *win = NULL;
    reader_window(reader, &win);
    int major = 0, minor = 0;
    CHECK(gl4allGetVersion(&major, &minor), "driver");
    GL4ALLcontext *ctx = gl4allCreateContext(major, minor, 0, NULL);
    GL4ALLsurface *surf = gl4allCreateWindowSurface(win, 0, GL4ALL_SURFACE_DEPTH);
    if (!ctx || !surf) {
        fprintf(stderr, "no window-capable driver config; skipping\n");
        return 77;
    }
    CHECK(gl4allMakeCurrent(ctx, surf, surf), "make current");
    GLint vp[4];
    glGetIntegerv(GL_VIEWPORT, vp);
    CHECK(vp[2] == W && vp[3] == H, "window-sized default framebuffer %dx%d", vp[2], vp[3]);
    gl4allSwapInterval(surf, 0);

    /* frame 1: red, with the bottom-left quarter green (GL origin bottom-left) */
    glClearColor(1, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    glEnable(GL_SCISSOR_TEST);
    glScissor(0, 0, W / 2, H / 2);
    glClearColor(0, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    CHECK(gl4allSwapBuffers(surf), "swap 1");
    CHECK(next_frame(), "frame 1 presented");
    if (frame) {
        CHECK(near(px(W - 4, 4), 255, 0, 0, 255), "top right red: %d %d %d %d", px(W - 4, 4)[0],
              px(W - 4, 4)[1], px(W - 4, 4)[2], px(W - 4, 4)[3]);
        CHECK(near(px(4, H - 4), 0, 255, 0, 255), "bottom left green (no flip): %d %d %d",
              px(4, H - 4)[0], px(4, H - 4)[1], px(4, H - 4)[2]);
    }
    /* the application's state survives the present */
    CHECK(glIsEnabled(GL_SCISSOR_TEST), "scissor still enabled");
    GLfloat cc[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, cc);
    CHECK(cc[1] == 1 && cc[0] == 0, "clear color kept");
    CHECK_GL();
    glDisable(GL_SCISSOR_TEST);

    /* frame 2: transparent clear on an alpha-less surface is shown opaque, and
     * rendering continues in the default framebuffer after the swap */
    glClearColor(0, 0, 1, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    unsigned char back[4];
    t_pixel(10, 10, back);
    CHECK(back[2] == 255, "default framebuffer usable after swap");
    CHECK(gl4allSwapBuffers(surf), "swap 2");
    CHECK(next_frame(), "frame 2 presented");
    if (frame)
        CHECK(near(px(10, 10), 0, 0, 255, 255), "opaque blue: %d %d %d %d", px(10, 10)[0],
              px(10, 10)[1], px(10, 10)[2], px(10, 10)[3]);

    /* sustained presentation */
    const int N = 120;
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    for (int i = 0; i < N; i++) {
        glClearColor(i / (float)N, 0.5f, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        gl4allSwapBuffers(surf);
        next_frame();
    }
    clock_gettime(CLOCK_MONOTONIC, &b);
    double ms = ((b.tv_sec - a.tv_sec) * 1e3 + (b.tv_nsec - a.tv_nsec) / 1e6) / N;
    fprintf(stderr, "%dx%d window: %.2f ms per presented frame (incl. CPU readback)\n", W, H, ms);
    CHECK_GL();

    /* window lost (surfaceDestroyed): rendering goes on, frames are dropped */
    CHECK(gl4allSetSurfaceWindow(surf, NULL), "detach");
    glClearColor(1, 1, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    CHECK(gl4allSwapBuffers(surf), "swap while detached");
    CHECK_GL();
    /* detached swaps keep the on-screen pace (vsync at GL4ALL_REFRESH_RATE, 60 Hz),
     * and run free with interval 0 */
    if (!getenv("vblank_mode") && !getenv("GL4ALL_SWAP_INTERVAL")) {
        struct timespec p0, p1;
        gl4allSwapInterval(surf, 1);
        gl4allSwapBuffers(surf);
        clock_gettime(CLOCK_MONOTONIC, &p0);
        for (int i = 0; i < 10; i++)
            gl4allSwapBuffers(surf);
        clock_gettime(CLOCK_MONOTONIC, &p1);
        double paced = (p1.tv_sec - p0.tv_sec) * 1e3 + (p1.tv_nsec - p0.tv_nsec) / 1e6;
        CHECK(paced > 140 && paced < 400, "10 detached vsync swaps took %.0f ms (want ~167)", paced);
        gl4allSwapInterval(surf, 0);
        clock_gettime(CLOCK_MONOTONIC, &p0);
        for (int i = 0; i < 10; i++)
            gl4allSwapBuffers(surf);
        clock_gettime(CLOCK_MONOTONIC, &p1);
        double free_ms = (p1.tv_sec - p0.tv_sec) * 1e3 + (p1.tv_nsec - p0.tv_nsec) / 1e6;
        CHECK(free_ms < 50, "10 detached interval-0 swaps took %.0f ms", free_ms);
        fprintf(stderr, "detached: 10 swaps %.0f ms with vsync, %.1f ms without\n", paced, free_ms);
    }

    /* new window of another size (surfaceCreated): the surface follows it */
    const int W2 = 40, H2 = 30;
    AImageReader *reader2 = NULL;
    CHECK(reader_new(W2, H2, FORMAT_RGBA_8888, USAGE_CPU_READ_OFTEN | USAGE_GPU_COLOR_OUTPUT, 4,
                     &reader2) == 0, "second reader");
    ANativeWindow *win2 = NULL;
    reader_window(reader2, &win2);
    if (frame)
        image_delete(frame);
    frame = NULL;
    AImageReader *first = reader;
    reader = reader2;
    CHECK(gl4allSetSurfaceWindow(surf, win2), "attach new window");
    glClear(GL_COLOR_BUFFER_BIT);
    gl4allSwapBuffers(surf); /* presents the old size, then follows the window */
    next_frame();
    glClearColor(1, 0, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    CHECK(gl4allSwapBuffers(surf), "swap on the new window");
    CHECK(next_frame(), "frame on the new window");
    if (frame)
        CHECK(near(px(W2 - 1, H2 - 1), 255, 0, 255, 255) && near(px(0, 0), 255, 0, 255, 255),
              "new window filled: %d %d %d", px(W2 - 1, H2 - 1)[0], px(W2 - 1, H2 - 1)[1],
              px(W2 - 1, H2 - 1)[2]);
    unsigned char edge[4];
    t_pixel(W2 - 1, H2 - 1, edge);
    CHECK(edge[0] == 255 && edge[2] == 255, "default framebuffer resized to the new window");

    /* detach/attach racing with rendering on another thread */
    struct toggler tg = { surf, win2, 0, 0 };
    pthread_t th;
    pthread_create(&th, NULL, toggle_thread, &tg);
    for (int i = 0; i < 300; i++) {
        glClearColor(0, i / 300.0f, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        gl4allSwapBuffers(surf);
        AImage *img = NULL;
        if (reader_latest(reader2, &img) == 0 && img)
            image_delete(img);
    }
    tg.stop = 1;
    pthread_join(th, NULL);
    CHECK(tg.toggles > 0, "toggled %d times", tg.toggles);
    CHECK(gl4allSetSurfaceWindow(surf, win2), "attached after the race");
    glClearColor(0, 1, 1, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    CHECK(gl4allSwapBuffers(surf), "swap after the race");
    CHECK(next_frame(), "frame after the race");
    if (frame)
        CHECK(near(px(5, 5), 0, 255, 255, 255), "cyan after the race: %d %d %d", px(5, 5)[0],
              px(5, 5)[1], px(5, 5)[2]);
    CHECK_GL();
    fprintf(stderr, "detach/attach race: %d toggles during 300 frames\n", tg.toggles);

    if (frame)
        image_delete(frame);
    frame = NULL;
    gl4allMakeCurrent(NULL, NULL, NULL);
    gl4allDestroySurface(surf);
    gl4allDestroyContext(ctx);
    reader_delete(reader2);
    reader_delete(first);
    return t_report("t_android_window");
}
