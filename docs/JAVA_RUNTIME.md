# Java runtime

Games run on OpenJDK's HotSpot VM, cross-compiled for Android with the NDK and
loaded into the `:game` process. There is no Termux and no glibc: the VM links
against Android's own C library (Bionic) like any other app library.

| Runtime | For Minecraft | Status |
|---------|---------------|--------|
| JDK 21  | 1.20.5 and later, also runs 1.17 to 1.20.4 | arm64 runs on a phone; 32-bit ARM runs under emulation (see below) |
| JDK 17  | 1.17 to 1.20.4 | next |
| JDK 8   | 1.7 to 1.16 | later |
| JDK 25  | if a future version needs it | later |

## Building

```
scripts/jdk/build-jdk.sh arm64 build-jdk   # or: arm (32-bit, armeabi-v7a)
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
   `jdk21-android-<arch>.tar.xz`: 76 MB unpacked, 46 MB packed for arm64; 60 MB and 45 MB for arm.

GitHub Actions runs it too (`.github/workflows/jdk.yml`). It runs when
`scripts/jdk/` changes, or by hand (Actions → jdk → Run workflow), and
uploads the `jdk21-android-arm64` and `jdk21-android-arm` artifacts. The result is cached until the
script or patches change.

It needs a boot JDK 21 (`BOOT_JDK`) and the NDK (`ANDROID_NDK_HOME`, or the
newest under `$ANDROID_HOME/ndk`). A full build takes about an hour on 4 cores.

### What the patches change

| Where | Why |
|-------|-----|
| `elfFile.hpp` | Bionic's `<elf.h>` defines `ELF64_ST_TYPE` via `ELF_ST_TYPE`, which HotSpot redefines the other way round |
| `os_linux.cpp` | no glibc version strings; no `dlinfo`; `getloadavg` only from API 29 (uses `sysinfo`). If `sched_getcpu` fails, as it does on a Samsung Galaxy J7 Prime (Exynos 7870, 32-bit kernel), it reports CPU 0 instead of refusing to start |
| `os_posix.cpp`, `ProcessImpl_md.c` | `posix_spawn` only from API 28: use `vfork` + `execve`; the shell is `/system/bin/sh` |
| `javaThread_linux_aarch64.hpp`, `threadLS_linux_aarch64.S`, `macroAssembler_aarch64.cpp` | no ELF TLS before API 29, so `thread_local` is emulated and the assembly helper that reads `Thread::_thr_current` cannot link. On Android it is a plain C++ call instead, as on macOS |
| `jni_util_md.c` | no `__xpg_strerror_r`: wraps Bionic's GNU `strerror_r` |
| `EncodingSupport_md.c`, `utf_util.c` | no `iconv` before API 28. The platform encoding is UTF-8 anyway |
| `net_util_md.h` | needs `<netinet/in.h>` for `sockaddr_in` |
| `flags-cflags.m4` | Android's linker ignores `DT_RPATH`: link with `DT_RUNPATH` instead. Keeps `$ORIGIN` on 32-bit ARM, without `-z origin`: Android expands `$ORIGIN` anyway, and before Android 9 its linker warns about the flag for every library it loads. Adds the ARM flags for clang (`-DARM -fsigned-char -mfloat-abi=softfp`), which upstream only sets for gcc |
| `linux_arm_32.S` | written in the old divided assembly syntax; clang only takes unified syntax |
| `os_linux_arm.cpp` | no `<fpu_control.h>`; inline assembly without `%r0`. `current_stack_pointer` reads `sp` through an asm operand: with clang, the local register variable returned garbage, and the VM failed with `StackOverflowError` while starting |
| `templateInterpreterGenerator_arm.cpp` | in `arm-vfp-sflt` mode (VFP instructions, doubles passed in core registers, as Android's armeabi-v7a does), the interpreter's `Math` entries returned `sqrt`/`abs` in D0 and passed D0 to `sin`/`cos`/`log`/`pow`. Both belong in R0:R1. `Math.sqrt(2)` came out as 1.5e-313 and `String.format("%.3f", x)` as `0.000`. Upstream only builds hard-float on ARM Linux |
| `icache_arm.cpp`, `UnixNativeDispatcher.c` | casts for clang; Bionic already defines `__uint32_t` and friends |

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

The 32-bit ARM runtime (built with `--with-abi-profile=arm-vfp-sflt`) was
tested the same way with `qemu-arm-static`. There is no 32-bit emulator image
for API 26 or later, so it used Android 7.0's (API 24). For that test only,
a small preloaded library stubbed the API 26 functions it lacks (`shm*` and
`nl_langinfo`). `java -version` and the same test program passed, except the
child process and HTTPS, which need a device.

## In the launcher

The runtime ships inside the APK as
`assets/runtimes/jdk21-<abi>.tar.xz`. It is stored, not deflated again. Gradle
bundles every `jdk*-android-*.tar.xz` it finds in `build-jdk/` (or in the
directory given by `-PjdkRuntimeDir=`). In CI it comes from the jdk workflow's
cache. If scripts/jdk changed, both workflows start together, and the APK build
finishes first. Rerun the android workflow after the jdk workflow is done.

- **Unpacking** (`RuntimeInstaller`): on the first "Java runtime test", the
  launcher unpacks the runtime to `files/runtimes/jdk21/`. It uses the xz
  decoder `org.tukaani:xz` and a small tar reader that handles files,
  directories, symlinks and GNU long names. A marker file ties the unpacked
  copy to the APK, so an updated APK unpacks again.
- **Starting** (`jvm_launcher.c`): in the `:game` process it `dlopen`s
  `lib/libjli.so` and calls `JLI_Launch` with a java command line, on a thread
  with a 4 MB stack. It doesn't exec `bin/java`:
  - from Android 10, apps can't exec files from their data directory;
  - the `java` launcher re-execs itself when `LD_LIBRARY_PATH` changes.

  `/proc/self/exe` is `app_process`, so JLI finds the runtime from
  `libjli.so`'s own path instead.
- **Output:** fds 1 and 2 are redirected into `<cache>/jvm-crash/java-output.txt`.
  A thread follows the file and sends each line to logcat (tag `java`) and to the
  newest-40-lines buffer on screen. It's a file, not a pipe, because a VM that
  fails to start prints why and then calls `_exit()` straight away. A pipe would
  lose whatever the reader hadn't read yet. "Save logs now" adds the file's end
  to the saved log.
- **No restart loop:** when Java ends the process, Android recreates the
  activity with the same intent in a new process. The launcher puts its launch
  time in that intent. An output file newer than that time means Java already
  ran for this launch, so the screen shows its output instead of starting Java
  again. 0.2.3 looped like this on a phone whose kernel failed `getcpu`.
- **Options:**
  - `-Xrs`: ART's signal catcher owns SIGQUIT;
  - `-Djava.io.tmpdir`, `-Duser.home` and `-Duser.timezone`: Android has no
    `/tmp`, `HOME` or `TZ`;
  - `-Djdk.lang.Process.launchMechanism=VFORK`: `ProcessBuilder` without the
    `jspawnhelper` executable;
  - `-XX:ErrorFile=<cache>/jvm-crash/hs_err_pid%p.log`: "Save logs now" adds
    these crash reports to the saved log.
- **Heap pointer tagging is off** (`android:allowNativeHeapPointerTagging="false"`).
  From Android 11, `malloc` tags the top byte of pointers. HotSpot on aarch64
  keeps pointers in compiled code as 48-bit immediates, so a tagged pointer
  comes back without its tag, and `free` aborts with "Pointer tag ... was
  truncated". The first device test crashed this way, in
  `InlineCacheBuffer::update_inline_caches` at a safepoint.
- **Exiting:** `System.exit` ends the whole `:game` process, as the stock
  launcher would. Games call it on quit, so this needs handling before games
  run.

`app/src/javatest/JavaTest.java` (built into `assets/javatest.jar`, Java 8
bytecode) is the self-test. It checks:
- threads with JIT;
- floating point: `Math` against known values, interpreted and JIT-compiled,
  and `String.format("%.3f")`;
- zip;
- garbage collection;
- files;
- a child process;
- HTTPS to Minecraft's public version list;
- ImageIO.

Under qemu, `jvm_launcher.c` itself ran it: 5 checks passed and 2 can't pass
there:
- the child process: qemu can't exec a second arm64 binary;
- HTTPS: the test environment has no DNS for the emulated program.
