/* Starts a Java runtime in the :game process (dev.lwjgllauncher.NativeBridge.startJava).
 *
 * The runtime is OpenJDK's HotSpot built for Bionic (scripts/jdk). It is started the
 * way its own `java` launcher starts it: libjli.so's JLI_Launch, called in-process.
 * The `java` executable is not used: apps targeting Android 10+ cannot exec files from
 * their data directory, and the launcher would re-exec itself when LD_LIBRARY_PATH
 * changes. JLI finds the runtime from libjli.so's own path (/proc/self/exe is
 * app_process here, so the executable-based lookup fails first, as expected).
 *
 * stdout and stderr have no reader in an Android app: both are redirected into a
 * pipe, whose lines go to logcat (tag "java") and to a buffer shown on screen. */
#include <android/log.h>
#include <dlfcn.h>
#include <errno.h>
#include <jni.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define TAG "jvmlauncher"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, TAG, __VA_ARGS__)
#define JNI(name) JNIEXPORT __attribute__((visibility("default"))) Java_dev_lwjgllauncher_NativeBridge_##name

typedef int (*JLI_Launch_fn)(int argc, char **argv, int jargc, const char **jargv,
                             int appclassc, const char **appclassv, const char *fullversion,
                             const char *dotversion, const char *pname, const char *lname,
                             jboolean javaargs, jboolean cpwildcard, jboolean javaw, jint ergo);

/* Output buffer for the screen: the newest OUT_LINES lines. */
#define OUT_LINES 40
#define OUT_LINE_LEN 200
static pthread_mutex_t out_lock = PTHREAD_MUTEX_INITIALIZER;
static char out_lines[OUT_LINES][OUT_LINE_LEN];
static int out_next, out_count;
static char state[256] = "not started";

static void set_state(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void set_state(const char *fmt, ...)
{
    va_list ap;
    pthread_mutex_lock(&out_lock);
    va_start(ap, fmt);
    vsnprintf(state, sizeof(state), fmt, ap);
    va_end(ap);
    pthread_mutex_unlock(&out_lock);
}

static void add_line(const char *s)
{
    __android_log_write(ANDROID_LOG_INFO, "java", s);
    pthread_mutex_lock(&out_lock);
    snprintf(out_lines[out_next], OUT_LINE_LEN, "%s", s);
    out_next = (out_next + 1) % OUT_LINES;
    if (out_count < OUT_LINES)
        out_count++;
    pthread_mutex_unlock(&out_lock);
}

static void *stdio_reader(void *arg)
{
    int fd = (int)(intptr_t)arg;
    char buf[4096], line[1024];
    size_t len = 0;
    ssize_t n;
    while ((n = read(fd, buf, sizeof(buf))) > 0 || (n < 0 && errno == EINTR)) {
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] == '\n' || len == sizeof(line) - 1) {
                line[len] = 0;
                add_line(line);
                len = 0;
                if (buf[i] == '\n')
                    continue;
            }
            if (buf[i] != '\r')
                line[len++] = buf[i];
        }
    }
    if (len) {
        line[len] = 0;
        add_line(line);
    }
    return NULL;
}

/* Redirects fds 1 and 2 into a pipe read by stdio_reader. Once per process. */
static void redirect_stdio(void)
{
    static int done;
    int p[2];
    pthread_t t;
    if (done || pipe(p) != 0)
        return;
    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    dup2(p[1], STDOUT_FILENO);
    dup2(p[1], STDERR_FILENO);
    close(p[1]);
    if (pthread_create(&t, NULL, stdio_reader, (void *)(intptr_t)p[0]) == 0)
        pthread_detach(t);
    done = 1;
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

struct launch {
    char *home;
    char *workdir;
    int argc;
    char **argv; /* argv[0] = "java", NULL-terminated */
};

static void log_exit(void)
{
    /* System.exit() or a launcher error ends the whole process through exit(). */
    LOGI("process exiting (System.exit or a launcher error)");
}

static void *java_thread(void *arg)
{
    struct launch *l = arg;
    char path[1024];
    snprintf(path, sizeof(path), "%s/lib/libjli.so", l->home);

    if (chdir(l->workdir) != 0)
        LOGE("chdir %s: %s", l->workdir, strerror(errno));
    /* JLI re-execs itself when LD_LIBRARY_PATH names the JVM's directory: never here. */
    unsetenv("LD_LIBRARY_PATH");
    void *jli = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
    if (!jli) {
        set_state("could not load %s: %s", path, dlerror());
        LOGE("%s", state);
        return NULL;
    }
    JLI_Launch_fn launch = (JLI_Launch_fn)dlsym(jli, "JLI_Launch");
    if (!launch) {
        set_state("no JLI_Launch in %s", path);
        LOGE("%s", state);
        return NULL;
    }
    for (int i = 0; i < l->argc; i++)
        LOGI("arg %d: %s", i, l->argv[i]);
    set_state("running");
    atexit(log_exit);
    double t0 = now_s();
    int rc = launch(l->argc, l->argv, 0, NULL, 0, NULL, "21-lwjgllauncher", "21", "java", "openjdk",
                    JNI_FALSE, JNI_TRUE, JNI_FALSE, 0);
    double t = now_s() - t0;
    fflush(stdout);
    set_state("finished with exit code %d after %.1f s", rc, t);
    LOGI("JLI_Launch returned %d after %.1f s", rc, t);
    return NULL;
}

static char *dup_jstring(JNIEnv *env, jstring s)
{
    const char *c = (*env)->GetStringUTFChars(env, s, NULL);
    char *r = strdup(c);
    (*env)->ReleaseStringUTFChars(env, s, c);
    return r;
}

JNIEXPORT void JNICALL JNI(startJava)(JNIEnv *env, jclass cls, jstring jhome, jstring jworkdir,
                                      jobjectArray jargs)
{
    static int started;
    if (started) /* HotSpot cannot be created twice in one process */
        return;
    started = 1;
    struct launch *l = calloc(1, sizeof(*l));
    l->home = dup_jstring(env, jhome);
    l->workdir = dup_jstring(env, jworkdir);
    int n = (*env)->GetArrayLength(env, jargs);
    l->argc = n + 1;
    l->argv = calloc(n + 2, sizeof(char *));
    l->argv[0] = strdup("java");
    for (int i = 0; i < n; i++) {
        jstring s = (jstring)(*env)->GetObjectArrayElement(env, jargs, i);
        l->argv[i + 1] = dup_jstring(env, s);
        (*env)->DeleteLocalRef(env, s);
    }

    redirect_stdio();
    set_state("starting");
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 4 << 20);
    pthread_t t;
    if (pthread_create(&t, &attr, java_thread, l) == 0)
        pthread_detach(t);
    else
        set_state("could not start the launcher thread");
    pthread_attr_destroy(&attr);
}

/* Raw bytes, decoded as UTF-8 on the Java side: output may hold anything, and
 * NewStringUTF aborts on bytes that are not modified UTF-8. */
JNIEXPORT jbyteArray JNICALL JNI(javaStatus)(JNIEnv *env, jclass cls)
{
    static char buf[OUT_LINES * OUT_LINE_LEN + sizeof(state) + 8];
    pthread_mutex_lock(&out_lock);
    size_t len = snprintf(buf, sizeof(buf), "Java: %s\n", state);
    for (int i = 0; i < out_count && len < sizeof(buf); i++) {
        int idx = (out_next - out_count + i + OUT_LINES) % OUT_LINES;
        len += snprintf(buf + len, sizeof(buf) - len, "%s\n", out_lines[idx]);
    }
    if (len >= sizeof(buf))
        len = sizeof(buf) - 1;
    pthread_mutex_unlock(&out_lock);
    jbyteArray r = (*env)->NewByteArray(env, (jsize)len);
    if (r)
        (*env)->SetByteArrayRegion(env, r, 0, (jsize)len, (const jbyte *)buf);
    return r;
}
