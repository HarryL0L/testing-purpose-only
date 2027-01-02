/*
 * npolicy: what Android 17's own SELinux policy lets each kind of app do.
 *
 * The phone's kernel has the phone's policy, and this one can't be loaded. But it can be
 * read: at each start this asks libsepol (the library the policy was built with) about
 * every service and property the image names, for the domains that apps in a box
 * (native_nbox.cpp) get, and writes the answers down for those that go by them:
 *
 *   isolated DOMAIN     the domain of a process without an app's rights
 *   sdk N DOMAIN        the domain of an app made for Android's version N or newer
 *   DOMAIN find TYPE    it may get a service with this label   (libnpolicy.so, in servicemanager)
 *   DOMAIN add TYPE     it may offer one
 *   DOMAIN list -       it may ask for the names of all services
 *   DOMAIN read TYPE    it may read properties with this label (the app's helper)
 *   end                 the file is whole
 *
 *   npolicy ROOT OUT
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <sepol/debug.h>
#include <sepol/policydb/policydb.h>
#include <sepol/policydb/services.h>
#include <sepol/policydb/sidtab.h>
#include <sepol/sepol.h>

#define MAX_DOMAINS 32
static const char* const kParts[][2] = {{"system", "plat"}, {"system_ext", "system_ext"}, {"product", "product"},
                                        {"vendor", "vendor"}, {"odm", "odm"}};
static const char* const kPolicy[] = {"odm/etc/selinux/precompiled_sepolicy", "vendor/etc/selinux/precompiled_sepolicy"};
static const char* g_root;
static FILE* g_out;
static policydb_t g_db;
static sidtab_t g_sids;
static char g_domain[MAX_DOMAINS][64];
static int g_domains;

static int fail(const char* what) {
  fprintf(stderr, "npolicy: %s: %s\n", what, strerror(errno));
  return 1;
}

static int sid_of(const char* context, sepol_security_id_t* sid) {
  return sepol_context_to_sid(context, strlen(context) + 1, sid);
}

// -1: the policy doesn't know one of them
static int may(const char* from, const char* to, const char* cls, const char* perm) {
  sepol_security_id_t s, t;
  sepol_security_class_t c;
  sepol_access_vector_t av;
  struct sepol_av_decision d;
  if (sid_of(from, &s) || sid_of(to, &t) || sepol_string_to_security_class(cls, &c) ||
      sepol_string_to_av_perm(c, perm, &av) || sepol_compute_av(s, t, c, av, &d))
    return -1;
  return (d.allowed & av) == av;
}

static int add_domain(const char* name) {
  for (int i = 0; i < g_domains; i++) if (!strcmp(g_domain[i], name)) return 0;
  if (g_domains == MAX_DOMAINS || strlen(name) >= sizeof(g_domain[0])) return -1;
  strcpy(g_domain[g_domains++], name);
  return 0;
}

// seapp_contexts: the rules an app that is nothing special (not the system's, not
// signed with its keys) comes to, which name no more than these.
static int seapp(char* line) {
  const char *user = "", *domain = "", *sdk = "0";
  char* at;
  for (char* w = strtok_r(line, " \t\n", &at); w; w = strtok_r(NULL, " \t\n", &at)) {
    if (*w == '#') break;
    if (!strncmp(w, "user=", 5)) user = w + 5;
    else if (!strncmp(w, "domain=", 7)) domain = w + 7;
    else if (!strncmp(w, "minTargetSdkVersion=", 20)) sdk = w + 20;
    else if (strncmp(w, "type=", 5) && strncmp(w, "levelFrom=", 10)) return 0;
  }
  if (!*domain) return 0;
  if (!strcmp(user, "_isolated")) fprintf(g_out, "isolated %s\n", domain);
  else if (!strcmp(user, "_app")) fprintf(g_out, "sdk %d %s\n", atoi(sdk), domain);
  else return 0;
  return add_domain(domain);
}

static int each_line(const char* what, int (*f)(char*)) {
  int files = 0;
  for (size_t i = 0; i < sizeof(kParts) / sizeof(kParts[0]); i++) {
    char path[4096], line[4096];
    snprintf(path, sizeof(path), "%s/%s/etc/selinux/%s_%s_contexts", g_root, kParts[i][0], kParts[i][1], what);
    FILE* in = fopen(path, "re");
    if (!in) continue;
    files++;
    while (fgets(line, sizeof(line), in)) if (f(line)) { fclose(in); return -1; }
    fclose(in);
  }
  return files ? 0 : -1;
}

// The labels already asked about
static char** g_seen;
static size_t g_seen_n;
static char* context_of(char* line) {
  char *at, *name = strtok_r(line, " \t\n", &at);
  char* context = name && *name != '#' ? strtok_r(NULL, " \t\n", &at) : NULL;
  if (!context || strncmp(context, "u:object_r:", 11)) return NULL;
  for (size_t i = 0; i < g_seen_n; i++) if (!strcmp(g_seen[i], context)) return NULL;
  char** more = realloc(g_seen, (g_seen_n + 1) * sizeof(*g_seen));
  if (!more) return NULL;
  g_seen = more;
  return g_seen[g_seen_n++] = strdup(context);
}

static int ask(const char* context, const char* cls, const char* perm, const char* word) {
  char type[256], from[128];
  if (sscanf(context, "u:object_r:%255[^:]", type) != 1) return 0;
  for (int i = 0; i < g_domains; i++) {
    snprintf(from, sizeof(from), "u:r:%.63s:s0", g_domain[i]);
    int r = may(from, context, cls, perm);
    if (r < 0) fprintf(stderr, "npolicy: no answer about %s %s %s\n", g_domain[i], word, type);
    if (r > 0) fprintf(g_out, "%s %s %s\n", g_domain[i], word, type);
  }
  return 0;
}
static int service(char* line) {
  const char* c = context_of(line);
  return c ? ask(c, "service_manager", "find", "find") || ask(c, "service_manager", "add", "add") : 0;
}
static int property(char* line) {
  const char* c = context_of(line);
  return c ? ask(c, "file", "read", "read") : 0;
}

static int load(void) {
  char path[4096];
  FILE* in = NULL;
  for (size_t i = 0; !in && i < sizeof(kPolicy) / sizeof(kPolicy[0]); i++) {
    snprintf(path, sizeof(path), "%s/%s", g_root, kPolicy[i]);
    in = fopen(path, "re");
  }
  if (!in) return -1;
  struct policy_file pf;
  policy_file_init(&pf);
  pf.type = PF_USE_STDIO;
  pf.fp = in;
  int r = policydb_init(&g_db) || policydb_read(&g_db, &pf, 0) || policydb_load_isids(&g_db, &g_sids);
  fclose(in);
  return r || sepol_set_policydb(&g_db) || sepol_set_sidtab(&g_sids) ? -1 : 0;
}

int main(int argc, char** argv) {
  char tmp[4096];
  if (argc != 3) return fprintf(stderr, "usage: npolicy ROOT OUT\n"), 2;
  g_root = argv[1];
  sepol_debug(0);
  snprintf(tmp, sizeof(tmp), "%s.new", argv[2]);
  // (without one nothing is asked, rather than an old one's answers used)
  unlink(argv[2]);
  if (load()) return fail("the image's policy");
  if (!(g_out = fopen(tmp, "we"))) return fail(tmp);
  if (each_line("seapp", seapp) || !g_domains) return fail("seapp_contexts");
  if (each_line("service", service)) return fail("service_contexts");
  for (int i = 0; i < g_domains; i++) {
    char from[128];
    snprintf(from, sizeof(from), "u:r:%.63s:s0", g_domain[i]);
    if (may(from, "u:r:servicemanager:s0", "service_manager", "list") > 0) fprintf(g_out, "%s list -\n", g_domain[i]);
  }
  if (each_line("property", property)) return fail("property_contexts");
  fprintf(g_out, "end\n");
  if (ferror(g_out) | fclose(g_out) || rename(tmp, argv[2])) return fail(argv[2]);
  printf("npolicy: %d kinds of app, %zu labels\n", g_domains, g_seen_n);
  return 0;
}
