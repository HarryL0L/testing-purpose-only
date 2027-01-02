/*
 * libnpolicy.so, loaded into servicemanager: its question "may this caller?" goes to
 * npolicy's answers (Android's own policy) for apps in a box. nbinder says who calls: a
 * boxed app has its domain's context, all else "su", which that policy lets do anything.
 * Without the answers nothing is refused, as before there were any.
 */
#include <dlfcn.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef POLICY
#define POLICY "/data/misc/nbox/policy"
#endif
// (liblog's, whose headers aren't among bionic's)
enum { ANDROID_LOG_INFO = 4, ANDROID_LOG_WARN, ANDROID_LOG_ERROR };
int __android_log_print(int prio, const char* tag, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
#ifndef SAID_NO
#define SAID_NO "/data/misc/nbox/refused"  // (with what the helpers refused)
#endif
#define TAG "servicemanager"
#define EXPORT __attribute__((visibility("default")))

typedef int (*audit_fn)(void* data, unsigned short cls, char* buf, size_t size);
union selinux_callback {
  audit_fn func_audit;
  void* other;
};
#define SELINUX_CB_AUDIT 1

static audit_fn g_audit;
static char* g_policy;  // "\nDOMAIN WORD TYPE\n...end\n"

EXPORT void selinux_set_callback(int type, union selinux_callback cb) {
  void (*real)(int, union selinux_callback);
  if (type == SELINUX_CB_AUDIT) g_audit = cb.func_audit;
  *(void**)&real = dlsym(RTLD_NEXT, "selinux_set_callback");
  if (real) real(type, cb);
}

__attribute__((constructor)) static void load(void) {
  FILE* f = fopen(POLICY, "re");
  long n = f && fseek(f, 0, SEEK_END) == 0 ? ftell(f) : -1;
  char* b = n > 4 && n < (4 << 20) ? malloc((size_t)n + 2) : NULL;
  if (b) {
    rewind(f);
    b[0] = '\n';
    size_t got = fread(b + 1, 1, (size_t)n, f);
    b[got + 1] = '\0';
    if (got == (size_t)n && strcmp(b + got + 1 - 5, "\nend\n") == 0) g_policy = b;
    else free(b);
  }
  if (f) fclose(f);
  __android_log_print(g_policy ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, TAG, "npolicy: %s",
                      g_policy ? "apps in a box get the services Android's policy lets them" : "no answers, nothing is refused");
}

// servicemanager asks this only for a call without a context: one of its own, to itself
// (it registers as "manager"). The phone's answer would be that of an app.
EXPORT int getpidcon(int pid, char** context) {
  (void)pid;
  return (*context = strdup("u:r:su:s0")) ? 0 : -1;
}

// The type in "u:r:TYPE:s0..."
static bool type_of(const char* context, char* out, size_t size) {
  const char* p = context ? strchr(context, ':') : NULL;
  p = p ? strchr(p + 1, ':') : NULL;
  if (!p) return false;
  size_t n = strcspn(++p, ":");
  if (n == 0 || n >= size) return false;
  memcpy(out, p, n);
  out[n] = '\0';
  return true;
}

// Each refusal once: some apps ask again and again.
static bool first_time(const char* s) {
  static unsigned seen[512];
  static int n;
  unsigned h = 5381;
  for (; *s; s++) h = h * 33 + (unsigned char)*s;
  for (int i = 0; i < n; i++) if (seen[i] == h) return false;
  if (n == 512) return false;
  seen[n++] = h;
  return true;
}

// (servicemanager has one thread)
EXPORT int selinux_check_access(const char* scon, const char* tcon, const char* cls, const char* perm, void* aux) {
  char from[128], to[256], want[512], who[256] = "";
  if (!g_policy || strcmp(cls, "service_manager") != 0) return 0;
  if (!type_of(scon, from, sizeof(from))) return errno = EACCES, -1;
  if (strcmp(from, "su") == 0) return 0;
  if (strcmp(perm, "list") == 0) strcpy(to, "-");
  else if (!type_of(tcon, to, sizeof(to))) return errno = EACCES, -1;
  snprintf(want, sizeof(want), "\n%s %s %s\n", from, perm, to);
  if (strstr(g_policy, want)) return 0;
  if (g_audit && aux) g_audit(aux, 0, who, sizeof(who));
  // "pid=.. uid=.. name=..": without the pid
  const char* name = strstr(who, "name=");
  char once[600];
  snprintf(once, sizeof(once), "%s%s", want, name ? name : "");
  if (first_time(once)) {
    const char* uid = strstr(who, "uid=");
    FILE* f = fopen(SAID_NO, "ae");
    if (f) fprintf(f, "%s service %s %s\n", uid ? uid : from, perm, name ? "" : to), fclose(f);
    __android_log_print(ANDROID_LOG_WARN, TAG, "avc:  denied  { %s } for %s scontext=%s tcontext=%s tclass=%s permissive=0",
                        perm, who, scon, tcon, cls);
  }
  return errno = EACCES, -1;
}
