# Building

## Requirements

- JDK 17 or newer
- Android SDK with platform 36, build-tools 36.0.0, CMake 3.31.6 and
  NDK r28c (`ndk;28.2.13676358`, the NDK GL4ALL's app library is built and tested with)

```sh
sdkmanager "platforms;android-36" "build-tools;36.0.0" "ndk;28.2.13676358" "cmake;3.31.6"
echo "sdk.dir=/path/to/android-sdk" > local.properties
./gradlew assembleDebug
```

APKs are written per ABI, plus a universal one:

```
app/build/outputs/apk/debug/app-arm64-v8a-debug.apk
app/build/outputs/apk/debug/app-armeabi-v7a-debug.apk
app/build/outputs/apk/debug/app-universal-debug.apk
```

The release build (`./gradlew assembleRelease`) is signed with the debug key until a
release key is set up.

## GL4ALL

GL4ALL is built separately and dropped in as a prebuilt library. GL4ALL's
`tools/android/build-android-libs.sh` (0.1.11 and newer) builds it with the NDK for
every ABI, checks the results and packages `dist/gl4all-<version>-android.zip`; see
GL4ALL's `tools/android/BUILD-ANDROID.md` (it also covers CI and building on a phone
in Termux). Install the zip into the app with:

```sh
scripts/install-gl4all.sh gl4all-0.1.11-android.zip
```

which copies:

```
jniLibs/arm64-v8a/libgl4all.so    -> app/src/main/jniLibs/arm64-v8a/libgl4all.so
jniLibs/armeabi-v7a/libgl4all.so  -> app/src/main/jniLibs/armeabi-v7a/libgl4all.so
licenses/                         -> app/src/main/assets/licenses/gl4all/  (committed)
```

The libraries are ignored by git. Without them the app still builds and starts; the
launcher shows GL4ALL as missing and the test buttons are disabled. The license texts
must ship with the APK: glslang's license requires it.

Current version: GL4ALL 0.1.11 (NDK r28c, API 26, static libc++, glslang 16.7.0 built in).

## CI (GitHub Actions)

`.github/workflows/android.yml` runs on every push and pull request, and by hand
(Actions → android → Run workflow):

1. installs NDK r28c, CMake, Ninja and the Android platform on an Ubuntu runner;
2. if GL4ALL's source is in `external/gl4all` (vendored, or a git submodule), builds
   its Android libraries with GL4ALL's `tools/android/build-android-libs.sh` and
   installs them with `scripts/install-gl4all.sh` (`scripts/ci-gl4all.sh`). The result
   is cached until the GL4ALL source changes, so glslang is compiled only once;
3. builds the debug and release APKs and uploads them as the `lwjgl-launcher-apks`
   artifact.

Without `external/gl4all` the APKs are built without GL4ALL, with a warning.

## Testing on a phone

```sh
adb install -r app/build/outputs/apk/debug/app-universal-debug.apk
adb logcat -s gamebridge GL4ALL AndroidRuntime
```

On the launcher, tap **GL4ALL test: OpenGL 4.5 core** or **GL4ALL test:
compatibility profile**. Expected:

| Test | What you see | Overlay |
|---|---|---|
| Core | a rotating red/green/blue triangle on dark blue | renderer, `OpenGL 4.5 core` (3.3 on ES 3.1 drivers), size, fps |
| Compatibility | a rotating orange/cyan/purple triangle (display list) and a small orbiting quad (immediate mode) on dark red | renderer, compatibility version, size, fps |

Things to check in each test:

1. **Rotate** the phone: the picture keeps its proportions; the overlay shows the new size.
2. Press **Home**, wait a few seconds, return: rendering continues with the same
   context (the overlay shows "(in background)" while away, at about 60 fps, not more).
3. Press **Back**: the `:game` process exits (`adb shell pidof dev.lwjgllauncher:game`
   prints nothing), and the next test starts in a fresh process.

## Logs without adb

The app saves its own log (both processes: launcher, `gamebridge`, `GL4ALL`, crash
lines, with a device-info header) as a text file in **Download/LWJGL-Launcher/**:

- automatically each time you leave a test with Back;
- with **Save logs now** on the launcher, e.g. after the game process crashed
  (Android keeps the lines in its log buffer for a while).

Android 10 and newer need no permission. On Android 8 and 9 the launcher asks for the
storage permission once; without it, logs go to
`Android/data/dev.lwjgllauncher/files/logs/`.

To send results, include the overlay text and the newest log file.
