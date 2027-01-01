// Stopping Android 17: every program of it.
#pragma once
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <string>

// The ones /proc doesn't show this user (nguard, nkeys: their memory is closed).
// Found by trying each number: a signal reaches only this user's processes, and the
// app's own, one process with its threads, can always be looked up.
inline int StopHidden() {
  int max = 32768, killed = 0;
  if (FILE* f = fopen("/proc/sys/kernel/pid_max", "re")) {
    if (fscanf(f, "%d", &max) != 1) max = 32768;
    fclose(f);
  }
  for (pid_t pid = 2; pid <= max; pid++) {
    if (kill(pid, 0) != 0) continue;
    char link[64], exe[PATH_MAX];
    snprintf(link, sizeof(link), "/proc/%d/exe", pid);
    if (readlink(link, exe, sizeof(exe)) >= 0) continue;  // (seen by StopAll)
    if (kill(pid, SIGKILL) == 0) killed++;
  }
  return killed;
}

// SIGKILL every process whose executable is under dir/root (they show as
// /system/bin/linker64 ...).
inline int StopAll(const std::string& dir) {
  char real[PATH_MAX];
  std::string root = realpath((dir + "/root").c_str(), real) ? std::string(real) + "/" : dir + "/root/";
  int total = 0;
  for (int round = 0; round < 3; round++) {
    int killed = 0;
    DIR* d = opendir("/proc");
    if (!d) break;
    while (struct dirent* e = readdir(d)) {
      char* end;
      long pid = strtol(e->d_name, &end, 10);
      if (*end || pid <= 0 || pid == getpid()) continue;
      char link[64], exe[PATH_MAX];
      snprintf(link, sizeof(link), "/proc/%ld/exe", pid);
      ssize_t n = readlink(link, exe, sizeof(exe) - 1);
      if (n <= 0) continue;
      exe[n] = '\0';
      if (strncmp(exe, root.c_str(), root.size()) == 0 && kill((pid_t)pid, SIGKILL) == 0) killed++;
    }
    closedir(d);
    killed += StopHidden();
    total += killed;
    if (!killed) break;
    usleep(500000);
  }
  return total;
}
