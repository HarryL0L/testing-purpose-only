// libnguard.so, LD_PRELOADed into the programs that handle keys and the screen
// lock (keystore2, gatekeeper). To the phone's kernel all of Android 17 is one
// user, so any app in it could read their memory (/proc/PID/mem,
// process_vm_readv, ptrace). A program that isn't "dumpable" is closed to all of
// that, for its own user too. (KeyMint: the same in nkeys.) Since /proc hides
// such a program from the app as well, the app's stop looks for it by pid.
#include <sys/prctl.h>

__attribute__((constructor)) static void guard(void) { prctl(PR_SET_DUMPABLE, 0, 0, 0, 0); }
