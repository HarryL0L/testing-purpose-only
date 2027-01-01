# sandcheck

Could apps be kept apart inside one Android app? To the kernel all of Android 17 in
native mode is one user. This tries on the phone what could separate its apps: memory
closed to others, and a kernel filter under which an app opens nothing by itself (no
files, no /dev/binder, no local sockets, no other programs), with a helper that opens
its own files for it. In Termux:

    mkdir -p ~/android/sandcheck && cd ~/android/sandcheck
    curl -fLO https://raw.githubusercontent.com/HarryL0L/testing-purpose-only/native-android17/native/tools/sandcheck/sandcheck
    chmod +x sandcheck && env -u LD_PRELOAD ./sandcheck

It makes a folder next to itself and removes it. Nothing is sent, and nothing personal is
read or printed. sandcheck is sandcheck.c through build.sh.
