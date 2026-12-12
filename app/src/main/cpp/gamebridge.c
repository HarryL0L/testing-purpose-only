/* JNI side of the :game process (dev.lwjgllauncher.NativeBridge).
 *
 * Window handling follows the Android SurfaceHolder contract:
 *  - surfaceChanged gives a window: before the GL4ALL surface exists it is handed
 *    to the render thread, afterwards it is attached with gl4allSetSurfaceWindow;
 *  - surfaceDestroyed detaches it. gl4allSetSurfaceWindow(NULL) returns only once
 *    no present is using the old window, so the window is never touched after
 *    surfaceDestroyed returns. The GL context survives: rendering goes on and the
 *    frames are dropped (and paced) until a new window arrives.
 * The render thread never holds `lock` while it renders or presents, so the UI
 * thread can always take it. */
#include "gl4all_loader.h"
#include "test_scenes.h"

#include <GL/glcorearb.h>
#include <android/log.h>
#include <android/native_window_jni.h>
#include <jni.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define TAG "gamebridge"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)
#define JNI(name) JNIEXPORT __attribute__((visibility("default"))) Java_dev_lwjgllauncher_NativeBridge_##name

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static ANativeWindow *pending_window; /* waiting for the surface to be created (ref held) */
static ANativeWindow *attached_window; /* window the GL4ALL surface is on (ref held) */
static GL4ALLsurface *surface;       /* created by the render thread */
static int win_w, win_h;
static atomic_bool quit;
static bool thread_running;
static pthread_t thread;
static int test_id;

static pthread_mutex_t status_lock = PTHREAD_MUTEX_INITIALIZER;
static char status_text[512] = "starting";

static void set_status(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void set_status(const char *fmt, ...)
{
    char buf[sizeof(status_text)];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    pthread_mutex_lock(&status_lock);
    memcpy(status_text, buf, sizeof(buf));
    pthread_mutex_unlock(&status_lock);
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void *render_main(void *arg)
{
    const struct scene *sc = scene_get(test_id);
    char err[256] = "";

    /* context first: it does not need a window */
    GL4ALLcontext *ctx = NULL;
    int major = 0, minor = 0;
    for (int i = 0; sc->versions[i][0] && !ctx; i++) {
        major = sc->versions[i][0];
        minor = sc->versions[i][1];
        ctx = gl4all.CreateContext(major, minor, sc->flags, NULL);
    }
    if (!ctx) {
        int vmaj = 0, vmin = 0;
        gl4all.GetVersion(&vmaj, &vmin);
        set_status("%s: no context (device supports OpenGL %d.%d)", sc->name, vmaj, vmin);
        LOGE("no %s context", sc->name);
        return NULL;
    }

    /* wait for the first window */
    pthread_mutex_lock(&lock);
    while (!pending_window && !quit)
        pthread_cond_wait(&cond, &lock);
    if (!quit) {
        surface = gl4all.CreateWindowSurface(pending_window, 0,
                                             GL4ALL_SURFACE_DEPTH | GL4ALL_SURFACE_STENCIL |
                                                 GL4ALL_SURFACE_DOUBLEBUFFER);
        if (surface) {
            attached_window = pending_window; /* keep our reference for identity checks */
            pending_window = NULL;
        }
    }
    pthread_mutex_unlock(&lock);
    if (quit || !surface) {
        if (!quit)
            set_status("gl4allCreateWindowSurface failed (see logcat, tag GL4ALL)");
        gl4all.DestroyContext(ctx);
        return NULL;
    }

    gl4all.MakeCurrent(ctx, surface, surface);
    PFNGLGETSTRINGPROC getString = (PFNGLGETSTRINGPROC)gl4all.GetProcAddress("glGetString");
    char renderer[200];
    snprintf(renderer, sizeof(renderer), "%s\n%s",
             getString ? (const char *)getString(GL_RENDERER) : "?",
             getString ? (const char *)getString(GL_VERSION) : "?");
    LOGI("%s context %d.%d: %s", sc->name, major, minor, renderer);

    if (!sc->init(err, sizeof(err))) {
        set_status("%s\n%s\nscene init failed: %s", sc->name, renderer, err);
        LOGE("scene init: %s", err);
    } else {
        double start = now_s(), fps_start = start, last_log = start;
        int frames = 0;
        long total_frames = 0;
        float fps = 0;
        while (!atomic_load(&quit)) {
            pthread_mutex_lock(&lock);
            int w = win_w, h = win_h;
            bool attached = attached_window != NULL;
            pthread_mutex_unlock(&lock);
            if (w <= 0 || h <= 0)
                w = h = 1;
            sc->draw(w, h, (float)(now_s() - start));
            gl4all.SwapBuffers(surface); /* paced by vsync, or by GL4ALL while detached */
            if (total_frames++ == 0)
                LOGI("first frame presented %.0f ms after start", (now_s() - start) * 1e3);
            frames++;
            double t = now_s();
            if (t - fps_start >= 1.0) {
                fps = frames / (float)(t - fps_start);
                frames = 0;
                fps_start = t;
                set_status("%s (context %d.%d)\n%s\n%dx%d, %.1f fps%s", sc->name, major, minor,
                           renderer, w, h, fps, attached ? "" : " (in background)");
                if (t - last_log >= 5.0) { /* the overlay text, also in the saved log */
                    LOGI("%dx%d, %.1f fps%s, %ld frames", w, h, fps,
                         attached ? "" : " (detached)", total_frames);
                    last_log = t;
                }
            }
        }
        sc->fini();
    }

    gl4all.MakeCurrent(NULL, NULL, NULL);
    pthread_mutex_lock(&lock);
    gl4all.DestroySurface(surface);
    surface = NULL;
    if (attached_window)
        ANativeWindow_release(attached_window);
    attached_window = NULL;
    pthread_mutex_unlock(&lock);
    gl4all.DestroyContext(ctx);
    LOGI("render thread finished");
    return NULL;
}

JNIEXPORT void JNICALL JNI(setEnv)(JNIEnv *env, jclass cls, jstring name, jstring value)
{
    const char *n = (*env)->GetStringUTFChars(env, name, NULL);
    const char *v = (*env)->GetStringUTFChars(env, value, NULL);
    setenv(n, v, 1);
    (*env)->ReleaseStringUTFChars(env, name, n);
    (*env)->ReleaseStringUTFChars(env, value, v);
}

JNIEXPORT jstring JNICALL JNI(loadGl4all)(JNIEnv *env, jclass cls, jstring path)
{
    const char *p = (*env)->GetStringUTFChars(env, path, NULL);
    char err[512] = "";
    bool ok = gl4all_load(p, err, sizeof(err));
    (*env)->ReleaseStringUTFChars(env, path, p);
    if (!ok)
        LOGE("%s", err);
    return ok ? NULL : (*env)->NewStringUTF(env, err);
}

JNIEXPORT void JNICALL JNI(startTest)(JNIEnv *env, jclass cls, jint test)
{
    pthread_mutex_lock(&lock);
    if (!thread_running) {
        test_id = test;
        atomic_store(&quit, false);
        thread_running = pthread_create(&thread, NULL, render_main, NULL) == 0;
    }
    pthread_mutex_unlock(&lock);
}

JNIEXPORT void JNICALL JNI(setSurface)(JNIEnv *env, jclass cls, jobject jsurface, jint w, jint h)
{
    ANativeWindow *win = jsurface ? ANativeWindow_fromSurface(env, jsurface) : NULL;
    pthread_mutex_lock(&lock);
    if (win) { /* keep the last size while detached: a game must not see a 0x0 resize */
        win_w = w;
        win_h = h;
    }
    if (surface) {
        if (win != attached_window) {
            /* new window, or none (surfaceDestroyed): blocks until no present uses
             * the old one */
            double t0 = now_s();
            int ok = gl4all.SetSurfaceWindow(surface, win);
            if (win)
                LOGI("window attached: %dx%d, %s in %.1f ms", w, h, ok ? "ok" : "FAILED",
                     (now_s() - t0) * 1e3);
            else
                LOGI("window detached: %s in %.1f ms", ok ? "ok" : "FAILED", (now_s() - t0) * 1e3);
            if (attached_window)
                ANativeWindow_release(attached_window);
            attached_window = win; /* reference from ANativeWindow_fromSurface */
            win = NULL;
        }
    } else {
        if (pending_window)
            ANativeWindow_release(pending_window);
        pending_window = win; /* the render thread takes it */
        win = NULL;
        pthread_cond_broadcast(&cond);
    }
    pthread_mutex_unlock(&lock);
    if (win) /* same window as attached (surfaceChanged for a resize) */
        ANativeWindow_release(win);
}

JNIEXPORT jstring JNICALL JNI(status)(JNIEnv *env, jclass cls)
{
    char buf[sizeof(status_text)];
    pthread_mutex_lock(&status_lock);
    memcpy(buf, status_text, sizeof(buf));
    pthread_mutex_unlock(&status_lock);
    return (*env)->NewStringUTF(env, buf);
}

JNIEXPORT void JNICALL JNI(stop)(JNIEnv *env, jclass cls)
{
    pthread_mutex_lock(&lock);
    bool running = thread_running;
    atomic_store(&quit, true);
    pthread_cond_broadcast(&cond);
    pthread_mutex_unlock(&lock);
    if (running)
        pthread_join(thread, NULL);
    pthread_mutex_lock(&lock);
    thread_running = false;
    if (pending_window)
        ANativeWindow_release(pending_window);
    pending_window = NULL;
    pthread_mutex_unlock(&lock);
}
