/* SPDX-License-Identifier: LGPL-3.0-or-later */
/* GL4ALL logging. GL4ALL_DEBUG=0..4 selects verbosity (default 1: errors+warnings). */
#include "gl4a_internal.h"

#include <dlfcn.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ucontext.h>
#include <unwind.h>

int gl4a_log_level = GL4A_LOG_WARN;

/* GL4ALL_CRASH_HANDLER=1: print a symbolized backtrace on fatal signals. */
struct bt_state {
    int depth;
};

static _Unwind_Reason_Code bt_frame(struct _Unwind_Context *uc, void *arg)
{
    struct bt_state *st = arg;
    uintptr_t pc = _Unwind_GetIP(uc);
    if (!pc || st->depth++ > 40)
        return _URC_END_OF_STACK;
    Dl_info info;
    char line[512];
    if (dladdr((void *)pc, &info) && info.dli_fname) {
        snprintf(line, sizeof(line), "  #%02d %p %s(%s+0x%lx)\n", st->depth, (void *)pc,
                 info.dli_fname, info.dli_sname ? info.dli_sname : "?",
                 (unsigned long)(pc - (uintptr_t)(info.dli_sname ? info.dli_saddr : info.dli_fbase)));
    } else {
        snprintf(line, sizeof(line), "  #%02d %p\n", st->depth, (void *)pc);
    }
    write(2, line, strlen(line));
    return _URC_NO_REASON;
}

static void print_addr(const char *what, uintptr_t pc)
{
    Dl_info info;
    char line[512];
    if (pc && dladdr((void *)pc, &info) && info.dli_fname)
        snprintf(line, sizeof(line), "  %s %p %s+0x%lx (%s)\n", what, (void *)pc, info.dli_fname,
                 (unsigned long)(pc - (uintptr_t)info.dli_fbase),
                 info.dli_sname ? info.dli_sname : "?");
    else
        snprintf(line, sizeof(line), "  %s %p\n", what, (void *)pc);
    write(2, line, strlen(line));
}

static void crash_handler(int sig, siginfo_t *si, void *uctx)
{
    char head[128];
    snprintf(head, sizeof(head), "[gl4all] fatal signal %d (fault address %p) in tid %d (pid %d), backtrace:\n",
             sig, si ? si->si_addr : NULL, gettid(), getpid());
    write(2, head, strlen(head));
#if defined(__aarch64__)
    if (uctx) {
        const ucontext_t *uc = uctx;
        print_addr("pc", (uintptr_t)uc->uc_mcontext.pc);
        print_addr("lr", (uintptr_t)uc->uc_mcontext.regs[30]);
    }
#elif defined(__arm__)
    if (uctx) {
        const ucontext_t *uc = uctx;
        print_addr("pc", (uintptr_t)uc->uc_mcontext.arm_pc);
        print_addr("lr", (uintptr_t)uc->uc_mcontext.arm_lr);
    }
#endif
    struct bt_state st = { 0 };
    _Unwind_Backtrace(bt_frame, &st);
    signal(sig, SIG_DFL);
    raise(sig);
}

__attribute__((constructor)) static void log_init(void)
{
    const char *v = getenv("GL4ALL_DEBUG");
    if (v && *v)
        gl4a_log_level = atoi(v);
    v = getenv("GL4ALL_CRASH_HANDLER");
    if (v && *v && strcmp(v, "0") != 0) {
        struct sigaction sa;
        memset(&sa, 0, sizeof(sa));
        sa.sa_sigaction = crash_handler;
        sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
        sigaction(SIGSEGV, &sa, NULL);
        sigaction(SIGBUS, &sa, NULL);
        sigaction(SIGABRT, &sa, NULL);
    }
}

/* Android logcat (tag "GL4ALL"): used when stderr goes nowhere, as in app processes
 * (stderr is /dev/null there), or when GL4ALL_LOGCAT=1; GL4ALL_LOGCAT=0 disables it. */
static int (*logcat_write)(int prio, const char *tag, const char *msg);
static bool logcat_stderr_too;
static pthread_once_t logcat_once = PTHREAD_ONCE_INIT;

static bool stderr_discarded(void)
{
    struct stat err, null;
    if (fstat(2, &err) != 0)
        return true;
    return stat("/dev/null", &null) == 0 && S_ISCHR(err.st_mode) && err.st_rdev == null.st_rdev;
}

static void logcat_init(void)
{
    const char *v = getenv("GL4ALL_LOGCAT");
    bool use = v && *v ? strcmp(v, "0") != 0 : stderr_discarded();
    if (!use)
        return;
    void *h = dlopen("liblog.so", RTLD_NOW | RTLD_LOCAL);
    if (h)
        *(void **)&logcat_write = dlsym(h, "__android_log_write");
    /* forced on while stderr is in use: keep both */
    logcat_stderr_too = !stderr_discarded();
}

void gl4a_log(int level, const char *fmt, ...)
{
    static const char *tags[] = { "error", "warn", "info", "debug", "trace" };
    /* ANDROID_LOG_ERROR, _WARN, _INFO, _DEBUG, _VERBOSE */
    static const int prios[] = { 6, 5, 4, 3, 2 };
    if (level > gl4a_log_level)
        return;
    int l = level < 0 ? 0 : level > 4 ? 4 : level;
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    pthread_once(&logcat_once, logcat_init);
    if (logcat_write) {
        logcat_write(prios[l], "GL4ALL", buf);
        if (!logcat_stderr_too)
            return;
    }
    fprintf(stderr, "[gl4all:%s] %s\n", tags[l], buf);
}

const char *gl4a_enum_str(GLenum e)
{
    static __thread char bufs[4][16];
    static __thread int n;
    const char *s = gl4a_enum_name(e);
    if (s)
        return s;
    char *b = bufs[n++ & 3];
    snprintf(b, sizeof(bufs[0]), "0x%04X", e);
    return b;
}

const char *gl4a_getenv(const char *name)
{
    const char *v = getenv(name);
    return v && *v ? v : NULL;
}

/* GL4ALL_SWAP_INTERVAL, else Mesa's vblank_mode (0 never sync, 1 default off,
 * 2 default on, 3 always sync), else 1 */
int gl4a_default_swap_interval(void)
{
    const char *v = gl4a_getenv("GL4ALL_SWAP_INTERVAL");
    if (v)
        return atoi(v) < 0 ? 0 : atoi(v);
    v = gl4a_getenv("vblank_mode");
    if (v)
        return atoi(v) <= 1 ? 0 : 1;
    return 1;
}

/* the interval an application's glXSwapInterval* / eglSwapInterval gets: vblank_mode
 * 0 and 3 override it, as with Mesa */
int gl4a_app_swap_interval(int requested)
{
    if (requested < 0)
        requested = 0;
    if (gl4a_getenv("GL4ALL_SWAP_INTERVAL"))
        return requested;
    const char *v = gl4a_getenv("vblank_mode");
    if (v && atoi(v) == 0)
        return 0;
    if (v && atoi(v) >= 3 && requested < 1)
        return 1;
    return requested;
}

bool gl4a_env_bool(const char *name, bool def)
{
    const char *v = gl4a_getenv(name);
    if (!v)
        return def;
    return !(strcmp(v, "0") == 0 || strcasecmp(v, "false") == 0 || strcasecmp(v, "no") == 0);
}
