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

GL4ALL is built separately and dropped in as a prebuilt library. Build its app library
with the NDK (GL4ALL 0.1.11 or newer):

```sh
cmake -S gl4all -B build-arm64 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-26 \
  -DGL4ALL_ANDROID_APP=ON -DGL4ALL_BUILD_TESTS=OFF -DCMAKE_BUILD_TYPE=Release
ninja -C build-arm64
# same with -DANDROID_ABI=armeabi-v7a into build-arm
```

Copy the results into the app:

```
app/src/main/jniLibs/arm64-v8a/libgl4all.so
app/src/main/jniLibs/armeabi-v7a/libgl4all.so
```

They are ignored by git. Gradle strips their debug info when packaging. Without them
the app still builds and starts; the launcher shows GL4ALL as missing and the test
buttons are disabled. GL4ALL builds with `GL4ALL_FETCH_GLSLANG` compile glslang
in: ship glslang's `LICENSE.txt` with the APK (GL4ALL's `THIRD_PARTY_NOTICES`).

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

To send results, include the overlay text and `adb logcat -s gamebridge GL4ALL`.
