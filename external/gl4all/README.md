# GL4ALL — OpenGL 4 for All

GL4ALL is a from-scratch, userspace **OpenGL 4.5 core-profile** implementation for
Android that runs natively in [Termux](https://termux.dev) (not proot). It translates
desktop OpenGL to the device's own **OpenGL ES 3.2** driver (`/system/lib64/libEGL.so`,
`libGLESv3.so`). It contains no Mesa, Zink or GL4ES code; the only third-party pieces
are Khronos assets: the `gl.xml` registry and headers, glslang (Termux package) and
SPIRV-Cross (vendored).

On ES 3.1 drivers it still works and reports a lower desktop version (see
[Version reporting](#version-reporting)).

```
$ gl4all glxinfo -B | grep -E "renderer|core profile version"
OpenGL renderer string: GL4ALL on Mali-G77 MC9 (OpenGL ES 3.2 v1.r32p1-01eac0...)
OpenGL core profile version string: 4.5 (Core Profile) GL4ALL 0.1.11
```

It plugs into Termux's stock glvnd stack as a GLX vendor (`libGLX_gl4all.so.0`) and
an EGL vendor (`libEGL_gl4all.so.0`), so existing packages (`glxinfo`, `glmark2`,
SDL2, freeglut and PyOpenGL programs, …) use it unmodified, and headless desktop-GL
contexts work without any X server.

## Status

Primary test device: Mali-G77 MC9 (Dimensity 1200), Android 13, ES 3.2 driver r32p1.

* All GL 4.5 core entry points are implemented, including direct state access
  (`ARB_direct_state_access`, bind-to-edit with the previous bindings restored) and
  query buffer objects (`tools/coverage.py build` lists how each is implemented).
  GLSL 4.50 features ES lacks are lowered: fine/coarse derivatives map to the ES
  derivatives, `textureSamples`/`textureQueryLevels` read per-draw uniforms, and
  `gl_CullDistance` is emulated exactly with a per-vertex varying and a fragment
  discard when the driver has no `EXT_clip_cull_distance`.
* **glmark2 (desktop GL flavor): all 27 scenes that have reference images pass
  `--validate`**; the remaining 6 have no reference data and render.
* GLX 1.4 with `GLX_ARB_create_context(_profile)`, FBConfigs, pbuffers, pixmaps, swap
  control, `GLX_MESA_query_renderer`; tested with termux-x11, both directly and as a
  glvnd vendor. `glxinfo` reports 4.5 core; an SDL2 4.3-core program with a 4×MSAA
  window renders correctly.
* **OpenGL ES 2.0-3.2 contexts** through GLX (`GLX_EXT_create_context_es2_profile`) and
  EGL (`EGL_OPENGL_ES_API`) run on the device's driver directly: every exported entry
  point checks the current context's API (`generated/gl4a_dispatch.c`, ~1 ns per call)
  and GL4ALL only stands in for the default framebuffer (`src/core/es_profile.c`).
  `glmark2-es2 --validate` through `gl4all --egl`: all 27 reference scenes pass.
  No ES 1.x, by design.
* **Compatibility profile** (`src/compat`): legacy GLX/EGL requests and compatibility
  3.2+ requests get a `4.5 (Compatibility Profile)` context with immediate mode,
  matrix stacks, fixed-function lighting (8 lights, two-sided, color material,
  separate specular), texture environments and combiners, texture coordinate
  generation, fog, alpha test, user clip planes, point parameters and sprites, legacy
  vertex arrays, quads and polygons, display lists (generated from `gl.xml` for every
  listable command, including array draws, `glBitmap` and `glDrawPixels`),
  `glPushAttrib`, raster position, `glBitmap`, `glDrawPixels`/`glCopyPixels` and
  alpha/luminance/intensity textures, and the GLSL compatibility built-ins
  (`gl_Vertex`, `gl_Color`, `gl_MultiTexCoordN`, `ftransform()`, `gl_FrontColor`,
  `gl_TexCoord[]`, `gl_ModelViewProjectionMatrix` and the other matrices,
  `gl_LightSource[]`, `gl_FrontMaterial`, `gl_Fog`, `gl_Point`, ...), filled from the
  fixed-function state. Fixed-function drawing uses GLSL ES programs generated from the
  current state. `glxgears` and Mesa's fixed-function demos run;
  compared with Mesa's llvmpipe, the static ones match pixel for pixel.
* EGL 1.5 for desktop GL (`EGL_KHR_create_context`, surfaceless/no-config contexts,
  window and pbuffer surfaces, fence syncs) on the X11, Wayland, surfaceless and
  default platforms; SDL2 forced onto EGL renders correctly.
* **Wayland** (`EGL_KHR_platform_wayland`, `wl_egl_window`) for both desktop GL and
  GLES contexts, presented as `wl_shm` buffers (Termux compositors cannot import GPU
  buffers). `glmark2-wayland` and `glmark2-es2-wayland --validate`: all 27 reference
  scenes pass; GTK 4 renders through it. Note: weston's kiosk shell in Termux crashes
  when a second client connects (also with `weston-simple-shm`); its desktop shell
  does not. GTK 4 needs `GTK_IM_MODULE=simple` when its ibus module recurses.
* The test suite (`ctest`, 26 tests) passes against both an ES 3.2 and a forced ES 3.1
  context, and under AddressSanitizer/UBSan.
* Shader corpus: of the desktop/ES test shaders in Khronos' glslang repository that
  glslang accepts as standalone GL shaders, 139 translate and link on the Mali driver;
  the ones that do not hit driver limits (writable SSBOs/images in vertex shaders, no 8/64-bit
  integers, varying locations above 30, `textureQueryLod`, shader group vote,
  geometry streams) or the GLSL ES restrictions listed below
  (`tools/shader_corpus.c`).

* **Portability:** every GLSL ES program GL4ALL generates, and its internal shaders,
  is checked with glslang's GLSL ES front-end and linker before it reaches the driver
  (`GL4ALL_VALIDATE_ESSL`). The test suites run with this check made fatal for both
  ES 3.2 and ES 3.1 output, and every corpus program that links on the Mali driver
  also passes it, so GL4ALL does not depend on a lenient driver accepting invalid
  code. Programs using features GLSL ES cannot express fail at link time with a
  clear log instead.

### What is translated

| Area | How |
| --- | --- |
| GLSL 1.10 – 4.60 | glslang (OpenGL semantics) → SPIR-V → SPIR-V lowering → SPIRV-Cross → GLSL ES 3.20/3.10. Locations/bindings are *not* auto-assigned, so the app's explicit layouts and name-based linking survive. Original names are restored where SPIRV-Cross sanitizes them. GLSL ES sources are passed through untouched. |
| Legacy GLSL (`attribute`, `varying`, `texture2D`, `gl_FragColor`, `gl_FragData`) | Source-level shims before glslang. |
| Shader subroutines (GL 4.0) | Lowered in source before glslang: each subroutine uniform becomes a private `int` selector plus a `switch` dispatcher (arrays, `layout(index/location)` supported); the full subroutine query/set API is implemented on top. |
| Uniform initializers | Stripped from ES source, applied with `glUniform*` after link. |
| `glBindFragDataLocation(Indexed)`, unlocated MRT outputs | Locations decorated in SPIR-V at link time. |
| Integer/flat varyings, mismatched interpolation qualifiers | Fragment-stage qualifiers copied to the previous stage. |
| `gl_ClipDistance` (no `EXT_clip_cull_distance` on Mali) | Varyings from the last pre-rasterization stage (vertex, tessellation evaluation or geometry) + per-fragment `discard` (exact for planar distances). |
| `sampler1D*` | 2D / 2D-array textures of height 1 (texture objects remapped too). |
| `sampler2DRect*` | 2D sampler with coordinates normalized in SPIR-V; textures remapped with rectangle defaults. |
| `double` / `dvec*` / `dmat*` | Lowered to 32-bit floats (precision loss), `glUniform*d` converted. |
| Vertex-only programs | Empty fragment shader added (ES requires one). |
| Default framebuffer | Private FBO per context over shared surface storage; `glBindFramebuffer(…, 0)`, `glDrawBuffer(GL_BACK/GL_FRONT)`, attachment queries, invalidation etc. are remapped. |
| Texture formats | Desktop internal formats mapped to ES storage (`RGB16F/RGB32F` → RGBA so they stay renderable, `R16`/`RG16`/`RGBA16` → float when `EXT_texture_norm16` is missing, `DEPTH_COMPONENT32` → 32F, legacy and generic compressed formats, …). |
| Pixel transfers | Full CPU conversion engine for any format/type combination (BGRA, packed types, swap bytes, row length/skip/alignment/image height), through pixel unpack/pack buffers too. |
| S3TC (DXT1/3/5, sRGB), RGTC, BPTC (BC6H/BC7) | Decoded on the CPU when the driver lacks them; BPTC tables are generated from the Khronos Data Format Specification (`gen/gen_bptc.py`). |
| `glGetTexImage`, `glReadPixels` of depth/stencil | FBO readback; depth/stencil through a blit + shader pass that writes the bits to RGBA8. |
| Multisampled default framebuffer reads (`glReadPixels`, `glCopyTex*Image`) | Implicit resolve into a single-sample helper (ES refuses these reads). |
| `glClipControl` (`ARB_clip_control`, no `EXT_clip_control`) | Hidden transform in the last pre-rasterization stage: zero-to-one depth as z' = 2z − w (same clipping and window depth, some precision loss), upper-left origin as a y flip with the front face inverted. |
| `ARB_shader_draw_parameters` | `gl_BaseVertex`/`gl_BaseInstance`/`gl_DrawID` lowered in SPIR-V to per-draw uniforms; for indirect draws the vertex shader reads them from the command in the indirect buffer (R32I texel buffer), so nothing is read back. Drivers that ignore `baseInstance` in indirect commands (probed at first use) fall back to CPU-read commands. |
| `noperspective` varyings (no `NV_shader_noperspective_interpolation`) | The last pre-rasterization stage outputs value·w plus w, the fragment shader divides by the interpolated w (exact screen-linear interpolation), for variables and block members. |
| Dual-source blending (`ARB_blend_func_extended`) | With `EXT_shader_framebuffer_fetch`: the two outputs become private variables and the fragment shader evaluates the blend equation against the fetched color (all factors, all equations, blend color). |
| Depth clamp (no `EXT_depth_clamp`) | Program variant: near/far clipping is disabled by flattening z, the real depth goes to the fragment shader as a varying and is clamped to the depth range there (polygon offset applied in the shader). |
| Color logic ops (`glLogicOp`, all 16 ops) | Program variant with framebuffer fetch: the op is applied to the 8-bit values in the fragment shader. |
| `GL_FIRST_VERTEX_CONVENTION` | Program variant with a generated geometry shader that rotates each triangle/line so the first vertex provokes flat varyings. |
| Viewport arrays (`ARB_viewport_array`, 16 viewports, indexed scissor/depth range) | For programs whose geometry shader writes `gl_ViewportIndex`: the driver viewport becomes the bounding box of all viewports, the geometry shader maps each vertex from its viewport into it, and the fragment shader discards outside the viewport and its scissor box. Other draws use viewport 0 natively. |
| Read-only SSBOs in vertex/tessellation/geometry shaders (driver allows 0) | SPIR-V pass: loads become `texelFetch` from an RGBA32UI texel buffer over the bound range, using the block's std430/std140 offsets (structs, arrays, matrices, `.length()`); up to 12 blocks per stage, 13 texture units are reserved (12 + the indirect-buffer view). |
| `glPointSize`, `GL_CLIP_DISTANCEi` enables | GL4ALL-private uniforms updated before draws; hidden from all uniform reflection queries (`glGetActiveUniform*`, `glGetUniformIndices`, program-interface queries). |
| GLSL ES sources (`ARB_ES3_compatibility`) | Passed to the driver unchanged (compiled at `glCompileShader` for accurate logs). |
| Proxy textures, `GL_TEXTURE_LOD_BIAS` queries, swizzle RGBA, border color, `GL_CLAMP` | Emulated state. |
| `glMapBuffer`, `glGetBufferSubData`, `glClearBuffer(Sub)Data`, `glBufferStorage` | `glMapBufferRange` / compute-shader fills / `EXT_buffer_storage`. |
| Primitive restart with arbitrary index | A compute shader rewrites the indices to the fixed index on the GPU (no readback); fast path when they already match. |
| Base vertex / base instance | `EXT` entry points when present, otherwise vertex-binding offsets (exact). |
| Multi-draw (+indirect) | Loops / `EXT_multi_draw_indirect`. |
| `glPolygonMode` (no `NV_polygon_mode`) | A compute shader turns triangle lists/strips/fans (indexed or not) into line/point index lists on the GPU. |
| `glDrawTransformFeedback*` | Primitive count from an internal `TRANSFORM_FEEDBACK_PRIMITIVES_WRITTEN` query. |
| Conditional rendering | CPU evaluation of the query result. |
| `GL_SAMPLES_PASSED` | Approximated by `GL_ANY_SAMPLES_PASSED` (boolean result). |
| `glGetString(GL_EXTENSIONS)` in non forward-compatible contexts | Returned (leniency for old loaders). |
| `GL_FRAMEBUFFER_SRGB` | Starts disabled as in desktop GL (ES starts enabled); clears of sRGB buffers are compensated because the driver encodes clears regardless. |
| Driver quirks | Query results are cached after the first read (Mali returns 0 on re-read). Pending app errors survive GL4ALL's internal error checks. |

### Version reporting

The reported desktop version is derived from what the ES driver can do:

| ES driver capabilities | Reported |
| --- | --- |
| ES 3.0, or ES 3.1 without texture buffers | OpenGL 3.0 |
| + texture buffers (`EXT/OES_texture_buffer`) | OpenGL 3.1 |
| ES 3.1 + geometry shaders + draw-elements base vertex | OpenGL 3.3 core |
| + tessellation, cube-map arrays, gpu_shader5, sample shading, io blocks (= ES 3.2 or ES 3.1 + AEP) | **OpenGL 4.5 core** |

`GL4ALL_GL_VERSION=3.3` (any 3.0–4.5) overrides the reported version if an app needs a
higher version than the device strictly qualifies for and does not use the missing
features.

## Building

```sh
pkg install clang cmake ninja python glslang libx11 libxext xorgproto
pkg install wayland wayland-protocols weston   # optional: Wayland platform and its test
cmake -S . -B build -G Ninja -DCMAKE_INSTALL_PREFIX=$PREFIX
ninja -C build
cd build && ctest            # headless tests (t_glx needs DISPLAY)
ninja -C build install       # optional
```

Options: `-DGL4ALL_GLX=OFF` (no X11 dependency, headless API only),
`-DGL4ALL_WAYLAND=OFF` (EGL without the Wayland platform; also off when
wayland-client is not installed), `-DGL4ALL_BUILD_TESTS=OFF`,
`-DGL4ALL_NATIVE_TLS=OFF` (emulated TLS, required to load on Android 9 and older;
native ELF TLS needs Android 10+). The `egl_wayland` test starts its own headless
weston.

**32-bit (armv7) builds** for 32-bit Android (Termux `arm`; tested on a Mali-T830
under Android 8.1) are cross-compiled from an aarch64 Termux:

```sh
pkg install lld patchelf dpkg llvm curl binutils
tools/cross/build-arm.sh          # builds into build-arm/
tools/cross/build-arm.sh --deb    # and packages build-arm/gl4all_<version>_arm.deb
```

The script downloads Termux's `arm` packages (ndk-sysroot, libc++, compiler-rt,
glslang, SPIRV-Tools, X11/xcb, Wayland) into `build-arm-deps/`, never into `$PREFIX`,
and links against the 32-bit `libc.so`/`libm.so`/`libdl.so` from `/system/lib`. On a
device without 32-bit libraries, pull those three from a 32-bit phone and set
`GL4ALL_ARM_SYSLIB`. It builds with `-DGL4ALL_NATIVE_TLS=OFF`, so the result also
loads on Android 7-9.

## Using it

Ways to load GL4ALL; none replaces Termux's glvnd `libGL`/`libEGL`:

1. **glvnd vendor** (default): `libGLX_gl4all.so.0` is installed next to the other
   GLX vendors; setting `__GLX_VENDOR_LIBRARY_NAME=gl4all` makes glvnd dispatch GLX
   and GL to GL4ALL.
2. **direct**: `$PREFIX/lib/gl4all/` holds a self-contained `libGL.so.1` with
   `libGLX.so.0` / `libOpenGL.so.0` aliases; put it first in `LD_LIBRARY_PATH`. It also
   exports link-only stubs for every other GL symbol (compatibility profile etc.) so
   binaries such as freeglut load.
3. **EGL vendor**: `libEGL_gl4all.so.0` with `$PREFIX/share/gl4all/egl_vendor.json`.
   It serves desktop OpenGL and OpenGL ES 2.0-3.x contexts (but not ES 1.x), and is not
   registered globally; select it with
   `__EGL_VENDOR_LIBRARY_FILENAMES=$PREFIX/share/gl4all/egl_vendor.json`.

The `gl4all` launcher does either:

```sh
termux-x11 :0 &            # or any X server
export DISPLAY=:0
gl4all glmark2             # glvnd vendor mode
gl4all --direct glmark2    # LD_LIBRARY_PATH mode
gl4all --egl ./my_egl_app  # desktop GL or GLES 2/3 through EGL (also headless)
WAYLAND_DISPLAY=wayland-0 gl4all --egl glmark2-wayland   # Wayland clients use EGL
gl4all --info              # what this device gets (no X needed)
```

Firefox needs `--egl` (`gl4all --egl firefox`): its GPU probe and WebRender only use
EGL on X11. Without it, glvnd hands Firefox Mesa's software EGL (llvmpipe). By default
WebRender asks for an OpenGL ES 3.0 context, which GL4ALL passes through to the driver while
handling the window and presentation. To render through GL4ALL's desktop OpenGL instead, set
`gfx.egl.prefer-gles.enabled` to `false` in `about:config` and restart. The first start then
takes longer while WebRender's shaders are translated; later starts use the shader cache.
Check `about:support` → Graphics → Compositing (`WebRender`, not `WebRender (Software)`).

Without installing, use the launcher in the build tree, which points at the build
directory (`build/gl4all glmark2`, same options), or set the variables yourself:
`__GLX_VENDOR_LIBRARY_NAME=gl4all LD_LIBRARY_PATH=/path/to/GL4ALL/build/glvnd program`
(glvnd mode) or `LD_LIBRARY_PATH=/path/to/GL4ALL/build program` (direct mode).

Applications request a context normally (`glXCreateContextAttribsARB` with a core
profile, or any legacy GLX call). Core-profile and forward-compatible requests get a
core context; legacy requests (`glXCreateContext`, versions below 3.2) and
compatibility-profile requests get a compatibility context of the highest version, so
fixed-function programs such as `glxgears` work. `GL4ALL_COMPAT=0` gives every request
a core context instead, and `GL4ALL_STRICT_PROFILE=1` makes compatibility 3.2+ requests
fail.

Headless rendering without X is available through `include/GL4ALL/gl4all.h`
(`gl4allCreateContext`, `gl4allCreateSurface`, `gl4allMakeCurrent`,
`gl4allReadSurface`, `gl4allGetProcAddress`); the tests use it.

### In Android apps

GL4ALL works inside ordinary Android apps (no Termux, X server or Wayland): the
native API renders desktop OpenGL into an `ANativeWindow`, e.g. from a `SurfaceView`
(`ANativeWindow_fromSurface`), a `TextureView`'s `SurfaceTexture`, a
`NativeActivity` or an `AImageReader`.

```c
#include <GL4ALL/gl4all.h>
#include <android/native_window_jni.h>

ANativeWindow *win = ANativeWindow_fromSurface(env, surface);   /* from Java */
GL4ALLcontext *ctx = gl4allCreateContext(4, 5, 0, NULL);  /* | GL4ALL_CONTEXT_COMPATIBILITY_BIT */
GL4ALLsurface *s = gl4allCreateWindowSurface(win, 0, GL4ALL_SURFACE_DEPTH | GL4ALL_SURFACE_STENCIL);
ANativeWindow_release(win);          /* the surface holds its own reference */
/* surfaceDestroyed: gl4allSetSurfaceWindow(s, NULL); surfaceCreated: (s, newWin) */
gl4allMakeCurrent(ctx, s, s);
/* load GL through gl4allGetProcAddress (e.g. gladLoadGL((GLADloadfunc)gl4allGetProcAddress)) */
for (;;) {
    /* ... render with desktop OpenGL ... */
    gl4allSwapBuffers(s);            /* presents; the size follows the window */
}
```

- **Calling GL**: load the GL functions through `gl4allGetProcAddress` (glad, GLEW,
  epoxy and LWJGL's function loading all do this). An app process already has
  Android's `libGLESv2` loaded, which defines the same `gl*` names, so linking GL
  symbols directly can bind them to the ES library instead of GL4ALL.
- **Window lifecycle**: `gl4allSwapInterval(s, 0)` turns vsync off. In
  `surfaceDestroyed` call `gl4allSetSurfaceWindow(s, NULL)` before returning (it is
  safe from the UI thread while the render thread is drawing; frames are dropped
  until a window is attached again, and with vsync on the swaps keep the on-screen
  pace, `GL4ALL_REFRESH_RATE` Hz (default 60), instead of spinning), and in `surfaceCreated`
  `gl4allSetSurfaceWindow(s, newWindow)`. The window must not have another EGL
  surface connected (e.g. GLES rendering by the app itself) at the same time.
  Alpha-less surfaces are presented opaque.
- **Logging**: in an app (stderr discarded) GL4ALL logs to logcat with the tag
  `GL4ALL` (`adb logcat -s GL4ALL`); `GL4ALL_LOGCAT=1/0` forces it on or off.
- **Building the library**: one self-contained `libgl4all.so` (unversioned name,
  glslang built in, 16 KB page aligned for Android 15+ devices):

  ```sh
  cmake -S . -B build-app -G Ninja -DGL4ALL_ANDROID_APP=ON -DGL4ALL_BUILD_TESTS=OFF \
        -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK/build/cmake/android.toolchain.cmake \
        -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-24 -DANDROID_STL=c++_static
  ninja -C build-app        # -> build-app/libgl4all.so for jniLibs/arm64-v8a/
  ```

  `tools/android/build-android-libs.sh` does this for every ABI, checks the results and
  packages `dist/gl4all-<version>-android.zip` (libraries, header, licenses); it also runs
  on CI (`tools/android/github-actions-android.yml`) and, after
  `tools/android/setup-ndk-termux.sh`, on a phone. See `tools/android/BUILD-ANDROID.md`.

  `GL4ALL_ANDROID_APP` builds the native API only (no GLX, Wayland or glvnd) and
  turns on `GL4ALL_FETCH_GLSLANG`, which downloads glslang 16.7.0 (pinned by commit
  and SHA-256) and compiles it in (offline:
  `-DFETCHCONTENT_SOURCE_DIR_GLSLANG=/path/to/glslang`). With the NDK it also links
  the C++ runtime statically (`GL4ALL_STATIC_CXX`, default on there), leaving only
  system libraries as dependencies; with `-DGL4ALL_STATIC_CXX=OFF` ship the NDK's
  `libc++_shared.so` too. The app library loads the system EGL/GLES driver by name
  (public NDK libraries), accepting only copies from system partitions. With the NDK, `GL4ALL_NATIVE_TLS` follows `ANDROID_PLATFORM`: below
  `android-29` it is off, so the library also loads on Android 7-9 (any ABI). In
  Termux the same options work without the NDK toolchain file (then linked against
  `libc++_shared.so`). The APK must carry glslang's license
  (`share/doc/gl4all/third_party/glslang/LICENSE.txt` after `cmake --install`).
- **Shader cache**: set `GL4ALL_SHADER_CACHE_DIR` to the app's cache directory
  (`setenv` before the first GL4ALL call), otherwise shaders are recompiled at every
  start.
- `tests/t_android_window.c` exercises this path against an `AImageReader` window.

### Environment variables

| Variable | Effect |
| --- | --- |
| `GL4ALL_DEBUG=0..4` | Log level (default 1: errors and warnings; 3: debug; 4: trace). |
| `GL4ALL_DUMP_SHADERS=1` | Print every translated GLSL ES shader. |
| `GL4ALL_DUMP_SPIRV=dir` | Write the SPIR-V each stage hands to SPIRV-Cross to `dir/<stage>.spv` (for `spirv-dis`/`spirv-val`; set `GL4ALL_SHADER_CACHE=0` too, cached programs are not translated). |
| `GL4ALL_SWAP_INTERVAL=n` | Default swap interval (default 1 = paced to `GL4ALL_REFRESH_RATE`, 60 Hz). 0 = uncapped. |
| `vblank_mode=0..3` | Mesa's setting, honored when `GL4ALL_SWAP_INTERVAL` is unset: 0 = never sync (overrides the app), 1 = default off, 2 = default on, 3 = always sync. |
| `GL4ALL_REFRESH_RATE=hz` | Refresh rate used for swap pacing (default 60), also for Android window surfaces while no window is attached. |
| `GL4ALL_GL_VERSION=x.y` | Override the reported desktop GL version (3.0–4.5). |
| `GL4ALL_STRICT_PROFILE=1` | Refuse compatibility-profile 3.2+ context requests. |
| `GL4ALL_COMPAT=0` | Give legacy and compatibility-profile requests a core context (no fixed function). |
| `GL4ALL_SHADER_CACHE=0` | Disable the persistent shader cache. |
| `GL4ALL_SHADER_CACHE_DIR=dir` | Cache location (default `$XDG_CACHE_HOME/gl4all`, else `~/.cache/gl4all`). |
| `GL4ALL_ASYNC_PRESENT=0` | Present synchronously on the GL thread instead of the presenter thread. |
| `GL4ALL_XSHM=0` | Disable MIT-SHM presentation (falls back to `PutImage`). |
| `GL4ALL_EGL_LIBRARY`, `GL4ALL_GLES_LIBRARY` | Use a different system driver. |
| `GL4ALL_ES_VERSION=3.1` | Cap the ES context version (testing). |
| `GL4ALL_HIDE_ES_EXTENSIONS=all\|EXT_a,EXT_b` | Pretend the driver lacks extensions (testing degraded devices). |
| `GL4ALL_CRASH_HANDLER=1` | Print a symbolized backtrace on SIGSEGV/SIGBUS/SIGABRT. |
| `GL4ALL_PROFILE=1` | Log frame statistics (with `GL4ALL_DEBUG=2`): swaps/s, frames shown/s, dropped/s, presenter GPU wait and copy times, and per frame: GPU time (timer queries), CPU time and draw calls. |
| `GL4ALL_PROFILE_FINISH=1` | Profiling: also time a `glFinish` before and after presenting each frame (the real GPU cost on tiling GPUs, where timer queries see only part of it). Serializes CPU and GPU. |
| `GL4ALL_PROFILE_DRAWS=1` | Profiling: finish the GPU at every draw and log the time per program (labels from `glObjectLabel`). Very slow; relative costs only. |
| `GL4ALL_SKIP_PROGRAM=n`, `GL4ALL_SKIP_COUNT=n` | Profiling: drop the draws of program `n`, or the array draws of `n` vertices, to measure their cost. |
| `GL4ALL_DRI3=0` | Disable zero-copy presentation (see below) and copy frames with MIT-SHM. |
| `GL4ALL_MAX_FRAMES_IN_FLIGHT=n` | How many frames the app may run ahead of the GPU (default 3, like Android's triple-buffered swapchains; 0 = unlimited). |
| `GL4ALL_NO_SURFACELESS=1` | Use 1×1 pbuffers instead of `EGL_KHR_surfaceless_context`. |
| `GL4ALL_VALIDATE_ESSL=0\|1\|2` | Check generated GLSL ES with glslang: off, log problems (default), or fail the link. |
| `GL4ALL_COMPUTE_EMULATION=0` | Use the CPU fallbacks instead of compute shaders for index rewriting and buffer clears. |
| `GL4ALL_INDEX_RESPECIFY=0/1` | Re-allocate GPU-built index buffers before each compute write. On by default for Mali Midgard (Mali-T), whose driver keeps a CPU copy of index buffers and misses GPU writes to them. |
| `GL4ALL_LOGCAT=0/1` | Send GL4ALL's messages to Android logcat (tag `GL4ALL`). Default: on when stderr is discarded (`/dev/null`, as in app processes), otherwise off. |
| `GL4ALL_SSBO_TEXEL_BUFFERS=0` | Do not emulate storage blocks in vertex-stage shaders (frees the 8 reserved texture units). |
| `GL4ALL_BUFFER_SHADOW_MAX=bytes` | Largest dynamic buffer that keeps a CPU copy, so partial updates of a buffer that queued draws still read can re-upload it instead of stalling the driver (default 4194304; 0 = off). |

## Testing on your device

GL4ALL has only been verified on one GPU (Mali-G77). To check it on another
device, run inside termux-x11 (`pkg install glmark2` for one more check):

    gl4all --selftest            # or build/gl4all --selftest from the build tree

It runs the test suite three ways (as is, with strict GLSL ES 3.2 validation of
every shader GL4ALL generates, and as if the driver were ES 3.1), the CPU
fallbacks, presentation checks (picture orientation and colors, zero-copy and
copy paths), and `glmark2 --validate`. It prints a summary and writes a report
(`~/gl4all-selftest-<model>-<date>.txt`) with the device, Android build, X
server, the device's OpenGL ES driver (version, limits, extensions), what GL4ALL
offers on it and the output of any failing test. Send that file with bug
reports. Without an X display the presentation checks are skipped.
`gl4all-info --driver` alone prints the device driver's details.

### Khronos conformance tests

`tools/cts/run-cts.py` runs the Khronos VK-GL-CTS (`glcts`, built separately with
`-DDEQP_TARGET=x11_egl`) on a GL4ALL build tree, surviving crashing and hanging
cases, with results per suite in `<build>/cts/<tag>/`:

    tools/cts/run-cts.py --cts ~/VK-GL-CTS/build --build build --tag run1 --jobs 3 \
        --suite gl45 --suite gl45-es3 --suite gl45-es31 --suite gl45-single

`--only REGEX` runs a subset and `--resume` continues an interrupted run; on a
phone it stops below 20% battery unless charging. The GL 4.5 lists are KHR-GL45
(19,714 cases), the dEQP ES 3.0/3.1 tests on a desktop context (1,325 + 31,248),
KHR-Single-GL45 (11,348) and KHR-NoContext; GTF-GL45 needs the Khronos-member
`kc-cts` sources. Android's linker dedupes libraries by SONAME, so the runner
preloads `tools/cts/redirect_dlopen.c` to make `glcts` load GL4ALL's `libEGL.so`.

## Architecture

```
app ──GL 4.5 / GLX──► libGL.so.1 (GL4ALL)
                       ├─ generated/      gl.xml → 546 exported entry points (weak
                       │                  pass-through or stub), ES function table,
                       │                  glXGetProcAddress table, enum names
                       ├─ src/core/       hand-written translation (strong symbols
                       │                  override the generated weak defaults)
                       ├─ src/shader/     glslang → SPIR-V → spv_edit → SPIRV-Cross
                       ├─ src/egl/        dlopen of the system libEGL/libGLESv3,
                       │                  root ES context, capability probing;
                       │                  EGL 1.5 front-end (glvnd EGL vendor),
                       │                  Wayland presentation (wl_shm)
                       ├─ src/glx/        GLX 1.4, presentation to X11 (MIT-SHM),
                       │                  glvnd vendor entry point
                       └─ src/api/        native API (headless + Android windows), proc lookup
                            │
                            ▼ OpenGL ES 3.2 / 3.1 + extensions
                     /system/lib64/libGLESv3.so (vendor driver)
```

* `gen/gen_gl.py` reads `third_party/khronos/xml/gl.xml` and computes the GL 4.5 core
  command set (requires minus core-profile removals) and the ES 3.2 set. Every desktop
  command whose ES counterpart has the same name and semantics gets a weak forwarding
  definition; the others get a weak stub. Modules in `src/core/` define strong
  versions where translation is needed. ARB/EXT/KHR-suffixed names with identical
  signatures (e.g. `EXT_framebuffer_object`) resolve to the core functions.
* All GL4ALL contexts share one ES share group rooted in a hidden context, so the
  storage behind default framebuffers (surfaces) is usable from any context and
  thread. Object metadata (texture targets/formats, buffer state, shader sources,
  program bindings) lives in process-wide tables.
* The default framebuffer is a per-context FBO over the surface's renderbuffers.
  On X servers whose DRI3 accepts Android hardware buffers (termux-x11),
  presentation is zero-copy: `glXSwapBuffers` blits the frame into one of three
  `AHardwareBuffer`s (EGLImage-backed, shared with the server as DRI3 pixmaps with
  bottom-up rows), and the presenter thread presents it with the Present extension
  once the blit's fence signals; a buffer is reused when the server reports it
  idle. Otherwise `glXSwapBuffers` resolves/flips it with blits and starts an asynchronous
  `glReadPixels` into a pixel pack buffer guarded by an EGL fence. A presenter
  thread per window (own XCB connection, own ES context in the share group) waits
  for the fence and pushes the frame with MIT-SHM (`libandroid-shmem`), double
  buffered and paced by the server's completion events. With swap interval ≥ 1 the
  app is throttled by presentation (FIFO); with interval 0 frames the presenter
  cannot keep up with are dropped (mailbox), so rendering speed is not limited by
  the readback. Either way each swap waits for the GPU to finish the frame from three
  swaps earlier (as a swapchain would), so uncapped frame rates are real GPU
  throughput and the GPU queue never fills with frames nobody sees. The synchronous fallback reads straight into an `XImage`.
* On Wayland, `eglSwapBuffers` blits the frame into a texture (flipped to top-down
  rows) behind an EGL fence; a presenter thread per window (own ES context, own
  Wayland event queue) waits for the fence and the compositor's frame callback
  (swap interval ≥ 1), reads the texture as BGRA straight into a free `wl_shm`
  buffer (up to four, reused on `wl_buffer.release`) and commits it. Reading into
  client memory is about twice as fast as mapping a pixel pack buffer on Mali,
  which maps it uncached. Hidden windows get no frame callbacks; waits time out.
* Shaders are checked with glslang at `glCompileShader` time (for logs/status) and
  fully translated per program at `glLinkProgram`, when all stages and link-time
  state (`glBindFragDataLocation`, separability) are known. App shader objects are
  never compiled by the driver; temporary ES shaders are attached for the link.
* A persistent shader cache stores compile results and linked programs as driver
  program binaries, keyed by the sources, all link-time state and the GL4ALL/driver
  versions. A warm cache restores a program in ~0.3 ms instead of ~15 ms (glslang +
  SPIRV-Cross + driver compiler). Delete the cache directory to clear it.

## Known limitations

Missing on the Mali-G77 driver and not (or only partly) emulated:

* **Draw-state program variants** (depth clamp, logic op, first-vertex convention)
  are separate driver programs created on first use with that state (a short
  compile hitch); uniforms are mirrored to them. Separable programs/pipelines do not
  get variants. Logic ops and dual-source blending need `EXT_shader_framebuffer_fetch`.
* **Viewport arrays** are emulated only for programs that write `gl_ViewportIndex`
  in a geometry shader of a non-separable program; the bounding box must fit
  `GL_MAX_VIEWPORT_DIMS`.
* **Texture views** without `OES/EXT_texture_view` are emulated by copying the selected
  levels/layers into the view's own storage: correct for views of initialized
  textures (e.g. sRGB/linear reinterpretation), but later writes are not shared
  between the view and its original (a warning is printed once).
* **SSBOs in vertex/tessellation/geometry shaders** are read-only (writes and
  atomics fail to link, as do arrays of blocks), limited to 1 MiB per block (65536
  RGBA32UI texels), and bound ranges must respect the reported 64-byte
  `GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT`.
* `glShaderStorageBlockBinding` can only confirm the binding declared in the shader.
* Without `EXT_clip_cull_distance`, shaders that *read* `gl_in[].gl_ClipDistance`
  fail to link.
* `GL_LINE_SMOOTH`/`GL_POLYGON_SMOOTH`, `GL_TEXTURE_LOD_BIAS`, `glPatchParameterfv`
  default levels: accepted and ignored. Wireframe with primitive restart is exact for
  lists and strips, not for fans.
* Doubles are computed in single precision; `GL_SAMPLES_PASSED` reports 0/1. Blocks
  that give doubles explicit `offset`s fail to link when the single-precision layout
  cannot honour them (other explicit offsets are kept with padding members).
* **Transform feedback layouts in shaders** (`xfb_buffer`/`xfb_offset`/`xfb_stride`)
  are captured exactly only when ES can express them: one buffer, packed from offset
  0, or one variable per buffer. Gaps, larger strides, several variables in several
  buffers and doubles are captured packed (warned once); the program queries report
  the shader's layout. `gl_SkipComponents*`/`gl_NextBuffer` in
  `glTransformFeedbackVaryings` and geometry shader streams other than 0 are not
  supported.
* Multisample textures of integer formats get at most `GL_MAX_INTEGER_SAMPLES`
  samples (1 on Mali-G77); SNORM and 3-component integer formats are not
  color-renderable without `EXT_render_snorm` and friends.
* Tessellation/geometry shaders size points only with
  `EXT_tessellation_point_size`/`EXT_geometry_point_size`; otherwise points from them
  rasterize at size 1, while `gl_PointSize` values still pass between stages (as varyings)
  and reach transform feedback. In separable programs they are dropped (reads give 1.0).
  Without storage blocks or images in those stages on the driver
  (Mali-G77 has none), shaders using them there fail to link (except read-only blocks,
  above).
* Image formats in shaders follow ES rules: no `rg*` image formats, and `writeonly`
  images without a format qualifier are rejected.
* GLSL ES forbids some interface types desktop GLSL allows: array inputs in vertex
  shaders, struct varyings containing arrays, dynamically indexed fragment output
  arrays.
* Uniform/attribute names that are reserved in GLSL ES beyond `__`-sequences may be
  renamed by SPIRV-Cross.
* Compatibility profile gaps: ARB assembly programs (`GL_ARB_vertex_program`, `GL_ARB_fragment_program`), evaluators, selection
  and feedback, accumulation buffers, color index mode, line and polygon stipple,
  `glPixelTransfer`/`glPixelMap`, `glDrawPixels` of depth or stencil, per-vertex
  `glMaterial` inside `glBegin`/`glEnd`, separate front and back polygon modes, and
  `GL_DOUBLE` vertex arrays. `gl_TexCoord` indexed with a variable must be indexed that
  way in both stages; `gl_ClipVertex` is ignored; flat shading does not apply to the
  built-in color varyings.

## Layout

```
gen/            gl.xml code generator
src/            implementation (see Architecture)
include/GL4ALL/ public native API (headless, Android windows)
tests/          ctest suite (basic, shaders, draw, textures, contexts, extensions, glx)
tools/          coverage report, gl4all launcher, gl4all-info, swap benchmark, shader corpus runner,
                armv7 cross-build (tools/cross)
third_party/    Khronos registry + headers, SPIRV-Cross (see third_party/khronos/VERSIONS)
docs/           driver probe output for the reference device
```

## License

GL4ALL is free software: you can redistribute it and/or modify it under the terms of
the GNU Lesser General Public License as published by the Free Software Foundation,
either version 3 of the License, or (at your option) any later version
(`SPDX-License-Identifier: LGPL-3.0-or-later`). It is distributed in the hope that it
will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See `COPYING.LESSER` and
`COPYING` (the GNU GPL, version 3, which the LGPL refers to).

Any program may use GL4ALL as its OpenGL implementation, whatever its own license;
changes to GL4ALL itself are shared under the same terms.

Third-party parts keep their own licenses:

* `third_party/SPIRV-Cross`: Apache-2.0 (with MIT and CC-BY-4.0 parts, see its
  `LICENSES/`).
* `third_party/khronos`: Khronos registry files and headers (Apache-2.0 / MIT, as stated
  in each file).
* `src/core/bptc_tables.h`: generated from the Khronos Data Format Specification
  (`gen/gen_bptc.py`).
* glslang is linked from the system package, under its own licenses (see glslang's
  `LICENSE.txt`).
