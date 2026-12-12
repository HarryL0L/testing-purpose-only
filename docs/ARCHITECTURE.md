# Architecture

```
┌──────────── main process ────────────┐     ┌──────────────── :game process ─────────────────┐
│ LauncherActivity                     │     │ GameActivity (SurfaceView)                     │
│  device info, components, settings   │ ──► │  surfaceChanged/Destroyed ─► libgamebridge.so  │
│  (later: accounts, versions, files)  │     │                                │               │
└──────────────────────────────────────┘     │   render thread ◄──────────────┘               │
                                             │   (later: JVM main thread via JLI_Launch)      │
                                             │      │ desktop OpenGL                          │
                                             │      ▼                                         │
                                             │   libgl4all.so ── OpenGL ES 3.x ──► GPU driver │
                                             └────────────────────────────────────────────────┘
```

## Why a separate process

A JVM can be created only once per process (`JNI_CreateJavaVM` cannot be called
again), and a game may leave threads, native state and the GL context behind. The game
therefore runs in its own `:game` process, which exits when `GameActivity` finishes,
so every launch starts clean and the launcher UI survives a game crash.

## Window lifetime

Android destroys the `SurfaceView`'s window whenever the activity goes to the
background and creates a new one when it returns. A game cannot recreate its GL
context, so the context is never tied to a window:

1. The render thread creates the GL context at start, before any window exists.
2. The first window (`surfaceChanged`) is turned into a GL4ALL window surface.
3. `surfaceDestroyed` calls `gl4allSetSurfaceWindow(surface, NULL)`. It returns only
   once no frame is being presented to the old window, which is what Android requires
   before `surfaceDestroyed` returns. Rendering continues; frames are dropped and
   paced by GL4ALL.
4. The next `surfaceChanged` attaches the new window to the same surface.

## Loading native code

- `libgamebridge.so` is ours, built by the app's CMake build.
- `libgl4all.so` is loaded with `dlopen` by path from `nativeLibraryDir`, so the app
  works (and can report the problem) without it. Its GL functions are always looked up
  with `gl4allGetProcAddress`: the app process already has the system `libGLESv2`
  loaded, which defines the same `gl*` names.
- Native libraries are extracted to `nativeLibraryDir` as real files
  (`useLegacyPackaging`), because the JVM runtime and GL4ALL are loaded by path.
- GL4ALL settings are environment variables, set with `setenv` before it first runs:
  `GL4ALL_SHADER_CACHE_DIR` points at the app's cache directory.

## The JVM

The JVM runs in the same `:game` process in place of the test render thread:
`jvm_launcher.c` (in `libgamebridge.so`) `dlopen`s the runtime's `libjli.so` from
`files/runtimes/<name>/` and calls `JLI_Launch` with the java command line. Today it
runs the runtime self-test; the game comes next.
LWJGL's GLFW calls reach a GLFW replacement that uses the same window hand-off as
the test scenes. How the runtime itself is built and tested is in
[JAVA_RUNTIME.md](JAVA_RUNTIME.md).
