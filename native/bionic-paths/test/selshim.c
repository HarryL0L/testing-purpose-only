// For the whole-Android test only (android-test.yml): that machine's kernel has no SELinux, so
// reading a process's context fails there. Only the reading is stood in for: everything else
// libselinux does (checking and setting a context among it) runs as on the phone.
typedef int pid_t;
char* strdup(const char*);
static int ctx(char** c) { *c = strdup("u:r:untrusted_app_27:s0:c1,c256,c512,c768"); return *c ? 0 : -1; }
int getcon(char** c) { return ctx(c); }
int getcon_raw(char** c) { return ctx(c); }
int getpidcon(pid_t p, char** c) { (void)p; return ctx(c); }
int getpidcon_raw(pid_t p, char** c) { (void)p; return ctx(c); }
int getprevcon(char** c) { return ctx(c); }
