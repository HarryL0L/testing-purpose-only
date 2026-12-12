# Java runtime

Games run on OpenJDK's HotSpot VM, cross-compiled for Android with the NDK and
loaded into the `:game` process. There is no Termux and no glibc: the VM links
against Android's own C library (Bionic) like any other app library.

| Runtime | For Minecraft | Status |
|---------|---------------|--------|
| JDK 21  | 1.20.5 and later, also runs 1.17 to 1.20.4 | arm64 builds and runs (see below) |
| JDK 17  | 1.17 to 1.20.4 | next |
| JDK 8   | 1.7 to 1.16 | later |
| JDK 25  | if a future version needs it | later |

## Building

```
scripts/jdk/build-jdk.sh arm64 build-jdk
```

The script:
1. downloads the upstream source tarball, checks its SHA-256, and applies
   `scripts/jdk/patches/jdk21/`. The source comes from Red Hat's mirror
   (openjdk-sources.osci.io). Debian's copy strips out the third-party libraries
   bundled with the JDK.
2. prepares what configure insists on even for a headless build. It copies the
   X11/CUPS/fontconfig/ALSA headers from the host (on Debian/Ubuntu:
   `libx11-dev libxext-dev libxrender-dev libxrandr-dev libxtst-dev libxt-dev
   libxi-dev libcups2-dev libfontconfig-dev libasound2-dev`). It also makes an
   empty `libasound.so`, plus empty `libpthread.a` and `librt.a`, because both
   are part of Bionic's libc.
3. configures a headless, release, server-VM build with clang from the NDK.
   It targets API 26 and bundles zlib, libpng, freetype, harfbuzz and the rest.
4. runs `make images`, then `jlink`s a runtime. The result is
   `jdk21-android-<arch>.tar.xz`: 76 MB unpacked, 46 MB packed for arm64.

GitHub Actions runs it too (`.github/workflows/jdk.yml`). It runs when
`scripts/jdk/` changes, or by hand (Actions → jdk → Run workflow), and
uploads the `jdk21-android-arm64` artifact. The result is cached until the
script or patches change.

It needs a boot JDK 21 (`BOOT_JDK`) and the NDK (`ANDROID_NDK_HOME`, or the
newest under `$ANDROID_HOME/ndk`). A full build takes about an hour on 4 cores.

### What the patches change

| Where | Why |
|-------|-----|
| `elfFile.hpp` | Bionic's `<elf.h>` defines `ELF64_ST_TYPE` via `ELF_ST_TYPE`, which HotSpot redefines the other way round |
| `os_linux.cpp` | no glibc version strings; no `dlinfo`; `getloadavg` only from API 29 (uses `sysinfo`) |
| `os_posix.cpp`, `ProcessImpl_md.c` | `posix_spawn` only from API 28: use `vfork` + `execve`; the shell is `/system/bin/sh` |
| `javaThread_linux_aarch64.hpp`, `threadLS_linux_aarch64.S`, `macroAssembler_aarch64.cpp` | no ELF TLS before API 29, so `thread_local` is emulated and the assembly helper that reads `Thread::_thr_current` cannot link. On Android it is a plain C++ call instead, as on macOS |
| `jni_util_md.c` | no `__xpg_strerror_r`: wraps Bionic's GNU `strerror_r` |
| `EncodingSupport_md.c`, `utf_util.c` | no `iconv` before API 28. The platform encoding is UTF-8 anyway |
| `net_util_md.h` | needs `<netinet/in.h>` for `sockaddr_in` |
| `flags-cflags.m4` | Android's linker ignores `DT_RPATH`: link with `DT_RUNPATH` instead |

Configure has no switch to leave out the Serviceability Agent, which needs
glibc's core-file structures. The script turns it off in `spec.gmk` instead.
`libjsound.so` (javax.sound on ALSA) is removed from the runtime. Games play
sound through OpenAL.

## Testing without a phone

The arm64 runtime was tested in this repository's development environment
without an emulator. Instead it used `qemu-aarch64-static`, with the system
files of Google's Android 8.1 arm64 emulator image as its root, so the real
Android 8.1 `linker64` and Bionic `libc.so` were used:

```
qemu-aarch64-static -L <android-8.1-root> runtime/bin/java -version
openjdk version "21.0.13.0.3-internal" 2026-10-24
OpenJDK Runtime Environment (build 21.0.13.0.3-internal-lwjgllauncher)
OpenJDK 64-Bit Server VM (build 21.0.13.0.3-internal-lwjgllauncher, mixed mode)
```

A test program also passed:
- JIT-compiled loops on 4 threads;
- zip deflate/inflate;
- garbage collection;
- a TLS 1.3 context (needed for Microsoft sign-in);
- EC key generation;
- headless ImageIO PNG encoding.

Starting a child process can't be tested under qemu, because qemu can't exec a
second arm64 binary. That one needs a device.

## In the launcher (next)

- Extract the runtime to `files/runtimes/jdk21/`.
- In `:game`, `dlopen` `lib/libjli.so` and call `JLI_Launch`. Don't exec `bin/java`:
  - from Android 10, apps can't exec files from their data directory;
  - the `java` launcher re-execs itself when `LD_LIBRARY_PATH` changes.
- Pass `-Djdk.lang.Process.launchMechanism=VFORK`, so `ProcessBuilder` doesn't
  need the `jspawnhelper` executable.
