# LWJGL Launcher for Android

An Android launcher that runs desktop Java games built on LWJGL, aimed at
Minecraft: Java Edition 1.7 through the latest release. It runs them natively:

- a **HotSpot JVM built for Android** (Bionic libc), loaded inside the app;
- **LWJGL** native libraries built with the NDK, with a GLFW replacement that draws
  into an Android `SurfaceView`;
- desktop OpenGL (up to 4.5 core, plus the compatibility profile) through
  [GL4ALL](app/src/main/cpp/third_party/gl4all), which translates it to the
  phone's own OpenGL ES 3.x driver.

Targets: Android 8.0+ (API 26), `arm64-v8a` and `armeabi-v7a`.

## Status

| Milestone | State |
|---|---|
| App skeleton: launcher UI, `:game` process, `SurfaceView` → GL4ALL window surface | **done** |
| GL4ALL smoke tests (OpenGL 4.5 core and compatibility profile) | **done**, needs `libgl4all.so` (see below) |
| JVM: OpenJDK 8 / 17 / 21 built with the NDK, started in the `:game` process | next |
| LWJGL 3 natives + GLFW replacement on GL4ALL (Minecraft 1.13+) | planned |
| LWJGL 2 compatibility layer (Minecraft 1.7–1.12) | planned |
| Microsoft sign-in, version manifest and downloads, touch controls | planned |

## Layout

```
app/src/main/java/dev/lwjgllauncher/
  LauncherActivity   home screen (main process): device info, components, tests
  GameActivity       game screen, own ":game" process, SurfaceView; process exits with it
  NativeBridge       JNI entry points of libgamebridge.so
  Components         where native pieces live and which are present
app/src/main/cpp/
  gamebridge.c       window hand-off (surfaceChanged/Destroyed → GL4ALL), render thread
  gl4all_loader.c    dlopen binding to libgl4all.so
  test_scenes.c      GL 3.3+ core scene and fixed-function/display-list scene
  third_party/       GL4ALL public header (LGPL-3.0), Khronos headers (MIT)
app/src/main/jniLibs/<abi>/libgl4all.so   prebuilt GL4ALL (not in git)
```

See [docs/BUILDING.md](docs/BUILDING.md) for building and testing, and
[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for how the pieces fit together.
