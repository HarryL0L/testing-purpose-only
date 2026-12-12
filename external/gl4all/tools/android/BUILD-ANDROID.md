# Building GL4ALL for Android apps

`libgl4all.so` is GL4ALL's native API (desktop OpenGL 4.5 core / compatibility on the
device's OpenGL ES 3.2 driver, rendering into an `ANativeWindow`) as one library per ABI:
static libc++, glslang 16.7.0 built in, only `libc.so`, `libm.so` and `libdl.so` as
dependencies, 16 KB page aligned on 64-bit. Usage is in the GL4ALL README, section
"In Android apps"; the API is in `include/GL4ALL/gl4all.h`.

## In an app

Copy `jniLibs/<abi>/libgl4all.so` into `app/src/main/jniLibs/<abi>/` (or link it from
your CMake as an IMPORTED library), add `include/` to your include path, load GL through
`gl4allGetProcAddress`, and ship the texts in `licenses/` with the app (glslang's license
requires it).

## Recipe

Requirements: Android NDK r28c (`28.2.13676358`; newer NDKs should work), CMake >= 3.20,
Ninja, Python 3, zip, and access to github.com for the glslang source (pinned by commit
and SHA-256), or a local glslang 16.7.0 checkout in `GLSLANG_SOURCE`.

From the GL4ALL source tree:

```sh
export ANDROID_NDK=/path/to/android-ndk-r28c
tools/android/build-android-libs.sh            # -> dist/gl4all-<version>-android.zip
ABIS="arm64-v8a armeabi-v7a x86_64" ANDROID_API=26 tools/android/build-android-libs.sh
```

Each ABI is configured as:

```sh
cmake -S . -B build-android/<abi> -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=<abi> -DANDROID_PLATFORM=android-26 -DANDROID_STL=c++_static \
  -DGL4ALL_ANDROID_APP=ON -DGL4ALL_BUILD_TESTS=OFF -DCMAKE_BUILD_TYPE=Release
ninja -C build-android/<abi> GL          # -> build-android/<abi>/libgl4all.so
```

The script then strips the library and fails unless it needs only libc/libm/libdl and,
for a minimum API below 29, has no native TLS segment (Android 7-9 cannot load that;
GL4ALL's `GL4ALL_NATIVE_TLS` follows `ANDROID_PLATFORM` automatically).

## CI

`ci/github-actions-android.yml` is a GitHub Actions workflow (copy it to
`.github/workflows/`): Ubuntu runner, NDK r28c through Google's `sdkmanager`, the script
above, the zip as a build artifact. Any other CI needs the same four steps: check out,
install the NDK, run `tools/android/build-android-libs.sh`, keep `dist/*.zip`.

## On a phone (Termux, aarch64)

The NDK only ships x86_64 programs. `tools/android/setup-ndk-termux.sh` adds
wrappers that use Termux's LLVM with the NDK's sysroot, static libc++, runtime libraries
and toolchain file; then:

```sh
bash tools/android/setup-ndk-termux.sh <ndk-dir>
TOOLCHAIN_FILE=<ndk-dir>/termux-toolchain.cmake ANDROID_NDK=<ndk-dir> \
  bash tools/android/build-android-libs.sh
```

(`bash` explicitly: the script's `#!/usr/bin/env bash` line is for CI hosts.)

## Tested

This configuration (NDK r28c, API 26, static libc++) passed all GL4ALL tests, including
the Android window test, from `adb shell` with no other libraries: arm64-v8a on a
Mali-G77 (Android 13) and armeabi-v7a on a Mali-T830 (Android 8.1). The 0.1.11 arm64-v8a
library in this zip was also run against the test suite on the Mali-G77.
