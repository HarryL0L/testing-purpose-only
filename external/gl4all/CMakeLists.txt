# SPDX-License-Identifier: LGPL-3.0-or-later
cmake_minimum_required(VERSION 3.20)
project(GL4ALL VERSION 0.1.11 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(GL4ALL_BUILD_TESTS "Build the test suite" ON)
option(GL4ALL_GLX "Build the GLX (X11) window-system binding" ON)
option(GL4ALL_WAYLAND "Support the Wayland platform in GL4ALL's EGL (if wayland-client is found)" ON)
# Embedding in Android apps: one self-contained libgl4all.so (native API incl. Android
# window surfaces, unversioned SONAME as APKs require), without GLX, Wayland or glvnd.
option(GL4ALL_ANDROID_APP "Build a single libgl4all.so for Android apps" OFF)
option(GL4ALL_FETCH_GLSLANG "Build glslang from source into GL4ALL (no glslang package needed)"
       ${GL4ALL_ANDROID_APP})
# static C++ runtime by default for app builds with the NDK (Termux has no libc++_static)
if(GL4ALL_ANDROID_APP AND (ANDROID_NDK OR CMAKE_ANDROID_NDK))
  set(GL4ALL_STATIC_CXX_DEFAULT ON)
else()
  set(GL4ALL_STATIC_CXX_DEFAULT OFF)
endif()
option(GL4ALL_STATIC_CXX "Link the C++ runtime statically (NDK libc++_static)"
       ${GL4ALL_STATIC_CXX_DEFAULT})
if(GL4ALL_ANDROID_APP)
  set(GL4ALL_GLX OFF)
  set(GL4ALL_WAYLAND OFF)
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_package(Threads REQUIRED)
if(GL4ALL_FETCH_GLSLANG)
  # glslang as static libraries inside GL4ALL. Only the GLSL front end and SPIR-V
  # generation are used (the SPIR-V optimizer is disabled), so SPIRV-Tools is not
  # needed. Offline: -DFETCHCONTENT_SOURCE_DIR_GLSLANG=/path/to/glslang
  include(FetchContent)
  set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
  set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
  set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
  set(ENABLE_SPVREMAPPER OFF CACHE BOOL "" FORCE)
  set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
  set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
  set(ENABLE_PCH OFF CACHE BOOL "" FORCE)
  set(BUILD_EXTERNAL OFF CACHE BOOL "" FORCE)
  set(BUILD_SHARED_LIBS OFF)
  # glslang 16.7.0, pinned by commit and archive hash
  FetchContent_Declare(glslang
    URL https://github.com/KhronosGroup/glslang/archive/d1af4663be4afac702c852479b233a93272165b9.tar.gz
    URL_HASH SHA256=74806a9792383a064bff66be49fa205aaef241a13b4fb517ccb3a41b0a089413
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(glslang)
  # GL4ALL includes the installed layout (<glslang/SPIRV/GlslangToSpv.h>); in the
  # source tree those headers are in SPIRV/. Mirror them so the build does not depend
  # on an installed glslang's headers.
  file(GLOB GL4A_GLSLANG_SPIRV_HEADERS ${glslang_SOURCE_DIR}/SPIRV/*.h ${glslang_SOURCE_DIR}/SPIRV/*.hpp)
  file(COPY ${GL4A_GLSLANG_SPIRV_HEADERS} DESTINATION ${CMAKE_BINARY_DIR}/glslang-include/glslang/SPIRV)
  set(GL4A_GLSLANG_INCLUDE ${CMAKE_BINARY_DIR}/glslang-include)
else()
  find_package(glslang REQUIRED CONFIG)
endif()
# Android 15+ devices may use 16 KB pages; 64-bit libraries must be aligned for them.
if(CMAKE_SIZEOF_VOID_P EQUAL 8)
  add_link_options(-Wl,-z,max-page-size=16384)
endif()
if(GL4ALL_GLX)
  find_package(X11 REQUIRED)
endif()
if(GL4ALL_WAYLAND)
  find_package(PkgConfig)
  if(PkgConfig_FOUND)
    pkg_check_modules(WAYLAND IMPORTED_TARGET wayland-client wayland-egl)
  endif()
  if(NOT WAYLAND_FOUND)
    message(STATUS "wayland-client / wayland-egl not found: EGL without the Wayland platform")
    set(GL4ALL_WAYLAND OFF)
  endif()
endif()

set(KHRONOS ${CMAKE_SOURCE_DIR}/third_party/khronos)
set(GEN_DIR ${CMAKE_BINARY_DIR}/generated)
set(GEN_OUT
  ${GEN_DIR}/gl4a_es_table.h ${GEN_DIR}/gl4a_es_table.c ${GEN_DIR}/gl4a_entry.c
  ${GEN_DIR}/gl4a_procs.c ${GEN_DIR}/gl4a_enum_names.c ${GEN_DIR}/gl4a_cmdlist.txt
  ${GEN_DIR}/gl4a_ext_cmds.h ${GEN_DIR}/gl4a_link_stubs.c ${GEN_DIR}/gl4a_rename.h
  ${GEN_DIR}/gl4a_dispatch.c ${GEN_DIR}/gl4a_dlist.h ${GEN_DIR}/gl4a_dlist.c
  ${GEN_DIR}/gl4a_compat_enums.h ${GEN_DIR}/gl4a_compat_protos.h)
add_custom_command(
  OUTPUT ${GEN_OUT}
  COMMAND ${CMAKE_COMMAND} -E make_directory ${GEN_DIR}
  COMMAND Python3::Interpreter ${CMAKE_SOURCE_DIR}/gen/gen_gl.py ${KHRONOS}/xml/gl.xml ${GEN_DIR}
  DEPENDS ${CMAKE_SOURCE_DIR}/gen/gen_gl.py ${KHRONOS}/xml/gl.xml
  COMMENT "Generating GL entry points from gl.xml")

# SPIRV-Cross (GLSL backend only), built as a private static library.
set(SPVC ${CMAKE_SOURCE_DIR}/third_party/SPIRV-Cross)
add_library(gl4a_spirv_cross STATIC
  ${SPVC}/spirv_cross.cpp ${SPVC}/spirv_parser.cpp ${SPVC}/spirv_cross_parsed_ir.cpp
  ${SPVC}/spirv_cfg.cpp ${SPVC}/spirv_glsl.cpp)
target_include_directories(gl4a_spirv_cross PUBLIC ${SPVC})
target_compile_options(gl4a_spirv_cross PRIVATE -fvisibility=hidden -O2)

set(GL4A_SOURCES
  src/util/log.c
  src/util/map.c
  src/egl/backend.c
  src/core/context.c
  src/core/error.c
  src/core/get.c
  src/core/framebuffer.c
  src/core/state.c
  src/core/viewport.c
  src/core/compute.c
  src/core/texture.c
  src/core/pixels.c
  src/core/formats.c
  src/core/bptc.c
  src/core/buffer.c
  src/core/draw.c
  src/core/vertex.c
  src/core/query.c
  src/core/dsa.c
  src/core/es_profile.c
  src/core/program.c
  src/core/helpers.c
  src/core/shader_cache.c
  src/compat/compat_state.c
  src/compat/compat_immediate.c
  src/compat/compat_ffprog.c
  src/compat/compat_lists.c
  src/compat/compat_attrib.c
  src/compat/compat_pixels.c
  src/compat/compat_glsl.c
  src/shader/translate.cpp
  src/shader/spv_edit.cpp
  src/shader/coarsen.cpp
  src/api/gl4all_api.c
  src/api/android_window.c
  src/api/procaddr.c
  ${GEN_DIR}/gl4a_es_table.c
  ${GEN_DIR}/gl4a_entry.c
  ${GEN_DIR}/gl4a_procs.c
  ${GEN_DIR}/gl4a_dispatch.c
  ${GEN_DIR}/gl4a_dlist.c
  ${GEN_DIR}/gl4a_enum_names.c
  ${GEN_DIR}/gl4a_link_stubs.c)
if(GL4ALL_GLX)
  list(APPEND GL4A_SOURCES src/glx/glx.c src/glx/present_x11.c src/glx/presenter.c)
endif()

# All implementation objects, shared by libGL and the glvnd vendor library.
add_library(gl4a_objs OBJECT ${GL4A_SOURCES})
target_include_directories(gl4a_objs PUBLIC ${KHRONOS}/include ${GEN_DIR} src include
  ${GL4A_GLSLANG_INCLUDE})
target_compile_definitions(gl4a_objs PUBLIC GL4ALL_VERSION="${PROJECT_VERSION}"
  $<$<BOOL:${GL4ALL_GLX}>:GL4ALL_HAVE_GLX=1> $<$<BOOL:${GL4ALL_ANDROID_APP}>:GL4ALL_APP_LIBRARY=1>)
# Android 10+ (API 29) has native ELF TLS; emulated TLS costs a call per access.
# Builds that must load on Android 9 and older need it off: the default follows the
# NDK's minimum API level (ANDROID_PLATFORM), e.g. off for android-26.
if(DEFINED ANDROID_PLATFORM_LEVEL AND ANDROID_PLATFORM_LEVEL LESS 29)
  set(GL4ALL_NATIVE_TLS_DEFAULT OFF)
else()
  set(GL4ALL_NATIVE_TLS_DEFAULT ON)
endif()
option(GL4ALL_NATIVE_TLS "Use native ELF TLS (needs Android 10+)" ${GL4ALL_NATIVE_TLS_DEFAULT})
target_compile_options(gl4a_objs PUBLIC $<$<BOOL:${GL4ALL_NATIVE_TLS}>:-fno-emulated-tls> -fvisibility=hidden -Wall -Wextra -Wno-unused-parameter
  -Wno-missing-field-initializers $<$<COMPILE_LANGUAGE:CXX>:-fvisibility-inlines-hidden>)
# The implementation is compiled as gl4a_impl_*; the exported entry points
# (gl4a_dispatch.c) choose between it and the ES driver for ES-profile contexts.
target_compile_options(gl4a_objs PRIVATE -include ${GEN_DIR}/gl4a_rename.h)
set_source_files_properties(${GEN_DIR}/gl4a_dispatch.c ${GEN_DIR}/gl4a_procs.c ${GEN_DIR}/gl4a_dlist.c
  PROPERTIES COMPILE_DEFINITIONS GL4A_NO_RENAME=1)
target_link_libraries(gl4a_objs PUBLIC gl4a_spirv_cross glslang::glslang
  glslang::glslang-default-resource-limits dl m)
if(GL4ALL_GLX)
  find_library(XCB_LIB xcb REQUIRED)
  find_library(XCB_SHM_LIB xcb-shm REQUIRED)
  find_library(XCB_DRI3_LIB xcb-dri3 REQUIRED)
  find_library(XCB_PRESENT_LIB xcb-present REQUIRED)
  target_include_directories(gl4a_objs PUBLIC ${X11_INCLUDE_DIR})
  target_link_libraries(gl4a_objs PUBLIC ${X11_LIBRARIES} ${XCB_LIB} ${XCB_SHM_LIB} ${XCB_DRI3_LIB} ${XCB_PRESENT_LIB} Threads::Threads)
  if(X11_XShm_FOUND)
    target_link_libraries(gl4a_objs PUBLIC ${X11_Xext_LIB})
    target_compile_definitions(gl4a_objs PUBLIC GL4ALL_HAVE_XSHM=1)
  endif()
endif()

# libGL.so.1: GL + GLX + GL4ALL native API, for LD_LIBRARY_PATH use
# (libgl4all.so with GL4ALL_ANDROID_APP).
add_library(GL SHARED $<TARGET_OBJECTS:gl4a_objs>)
target_link_libraries(GL PRIVATE gl4a_objs)
target_link_options(GL PRIVATE -Wl,-Bsymbolic -Wl,--no-undefined -Wl,-z,nodelete
  -Wl,--version-script=${CMAKE_SOURCE_DIR}/src/exports.map)
if(GL4ALL_STATIC_CXX)
  target_link_options(GL PRIVATE -static-libstdc++)
endif()
set_property(TARGET GL APPEND PROPERTY LINK_DEPENDS ${CMAKE_SOURCE_DIR}/src/exports.map)
if(GL4ALL_ANDROID_APP)
  set_target_properties(GL PROPERTIES OUTPUT_NAME gl4all)
else()
  set_target_properties(GL PROPERTIES OUTPUT_NAME GL SOVERSION 1 VERSION 1.0.0)
  # glvnd-style aliases in the build tree, mirroring the installed layout
  add_custom_command(TARGET GL POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E create_symlink libGL.so.1 ${CMAKE_BINARY_DIR}/libGLX.so.0
    COMMAND ${CMAKE_COMMAND} -E create_symlink libGL.so.1 ${CMAKE_BINARY_DIR}/libOpenGL.so.0)
endif()

# libGLX_gl4all.so.0: glvnd vendor library (__GLX_VENDOR_LIBRARY_NAME=gl4all).
if(GL4ALL_GLX)
  add_library(GLX_gl4all SHARED $<TARGET_OBJECTS:gl4a_objs> src/glx/glvnd.c)
  set_target_properties(GLX_gl4all PROPERTIES SOVERSION 0 VERSION 0.0.0)
  target_link_libraries(GLX_gl4all PRIVATE gl4a_objs)
  target_link_options(GLX_gl4all PRIVATE -Wl,-Bsymbolic -Wl,--no-undefined -Wl,-z,nodelete
    -Wl,--version-script=${CMAKE_SOURCE_DIR}/src/glvnd.map)
  set_property(TARGET GLX_gl4all APPEND PROPERTY LINK_DEPENDS ${CMAKE_SOURCE_DIR}/src/glvnd.map)
  # a directory holding only the vendor library, for glvnd-mode tests
  add_custom_command(TARGET GLX_gl4all POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR}/glvnd
    COMMAND ${CMAKE_COMMAND} -E create_symlink ../libGLX_gl4all.so.0 ${CMAKE_BINARY_DIR}/glvnd/libGLX_gl4all.so.0)
endif()

# libEGL_gl4all.so.0: glvnd EGL vendor for desktop OpenGL
# (__EGL_VENDOR_LIBRARY_FILENAMES=.../egl_vendor.json).
if(NOT GL4ALL_ANDROID_APP)
add_library(EGL_gl4all SHARED $<TARGET_OBJECTS:gl4a_objs> src/egl/frontend.c)
set_target_properties(EGL_gl4all PROPERTIES SOVERSION 0 VERSION 0.0.0)
target_link_libraries(EGL_gl4all PRIVATE gl4a_objs)
if(GL4ALL_WAYLAND)
  target_sources(EGL_gl4all PRIVATE src/egl/wayland.c)
  target_compile_definitions(EGL_gl4all PRIVATE GL4ALL_HAVE_WAYLAND=1)
  target_link_libraries(EGL_gl4all PRIVATE PkgConfig::WAYLAND)
endif()
target_link_options(EGL_gl4all PRIVATE -Wl,-Bsymbolic -Wl,--no-undefined -Wl,-z,nodelete
  -Wl,--version-script=${CMAKE_SOURCE_DIR}/src/eglvnd.map)
set_property(TARGET EGL_gl4all APPEND PROPERTY LINK_DEPENDS ${CMAKE_SOURCE_DIR}/src/eglvnd.map)
file(WRITE ${CMAKE_BINARY_DIR}/glvnd/egl_vendor.json
  "{\"file_format_version\": \"1.0.0\", \"ICD\": {\"library_path\": \"${CMAKE_BINARY_DIR}/libEGL_gl4all.so.0\"}}\n")
file(WRITE ${CMAKE_BINARY_DIR}/egl_vendor.json.install
  "{\"file_format_version\": \"1.0.0\", \"ICD\": {\"library_path\": \"libEGL_gl4all.so.0\"}}\n")
endif()

# Installation: GL4ALL lives in its own library directory so it never shadows
# the system (glvnd) libGL; the `gl4all` launcher puts it first in the search path.
find_program(TERMUX_SHELL NAMES bash sh)
set(LAUNCHER_PERMS FILE_PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE
                   WORLD_READ WORLD_EXECUTE)
# build/gl4all runs programs against the build tree (no installation needed)
set(GL4ALL_LIBDIR ${CMAKE_BINARY_DIR})
set(GL4ALL_BINDIR ${CMAKE_BINARY_DIR})
set(GL4ALL_DATADIR ${CMAKE_BINARY_DIR}/glvnd)
set(GL4ALL_GLVND_DIR ${CMAKE_BINARY_DIR}/glvnd)
set(GL4ALL_TESTDIR ${CMAKE_BINARY_DIR}/tests)
configure_file(tools/gl4all.in ${CMAKE_BINARY_DIR}/gl4all @ONLY ${LAUNCHER_PERMS})
configure_file(tools/gl4all-selftest.in ${CMAKE_BINARY_DIR}/gl4all-selftest @ONLY ${LAUNCHER_PERMS})
# the installed launcher
set(GL4ALL_LIBDIR ${CMAKE_INSTALL_PREFIX}/lib/gl4all)
set(GL4ALL_BINDIR ${CMAKE_INSTALL_PREFIX}/bin)
set(GL4ALL_DATADIR ${CMAKE_INSTALL_PREFIX}/share/gl4all)
set(GL4ALL_GLVND_DIR "")
set(GL4ALL_TESTDIR ${CMAKE_INSTALL_PREFIX}/libexec/gl4all/tests)
configure_file(tools/gl4all.in ${CMAKE_BINARY_DIR}/install/gl4all @ONLY ${LAUNCHER_PERMS})
configure_file(tools/gl4all-selftest.in ${CMAKE_BINARY_DIR}/install/gl4all-selftest @ONLY
               ${LAUNCHER_PERMS})

# GL4ALL overhead benchmark: the same workload through GL4ALL and the system ES driver
add_executable(bench_overhead tools/bench_overhead.c)
target_include_directories(bench_overhead PRIVATE include ${KHRONOS}/include)
target_link_libraries(bench_overhead PRIVATE GL m)
find_library(SYSTEM_GLES GLESv3 PATHS /system/lib64 NO_DEFAULT_PATH)
find_library(SYSTEM_EGL EGL PATHS /system/lib64 NO_DEFAULT_PATH)
if(SYSTEM_GLES AND SYSTEM_EGL)
  add_executable(bench_overhead_native tools/bench_overhead.c)
  target_compile_definitions(bench_overhead_native PRIVATE NATIVE_ES)
  target_include_directories(bench_overhead_native PRIVATE ${KHRONOS}/include)
  target_link_libraries(bench_overhead_native PRIVATE ${SYSTEM_EGL} ${SYSTEM_GLES} m)
endif()

add_executable(gl4all-info tools/gl4all-info.c)
target_include_directories(gl4all-info PRIVATE include ${KHRONOS}/include)
target_link_libraries(gl4all-info PRIVATE GL)

if(GL4ALL_ANDROID_APP)
  # for jniLibs/<abi>/: the library and the header, nothing Termux-specific
  install(TARGETS GL LIBRARY DESTINATION lib)
  install(DIRECTORY include/ DESTINATION include)
else()
install(TARGETS GL LIBRARY DESTINATION lib/gl4all NAMELINK_SKIP)
if(GL4ALL_GLX)
  # glvnd looks vendor libraries up in the normal library path
  install(TARGETS GLX_gl4all LIBRARY DESTINATION lib NAMELINK_SKIP)
endif()
install(TARGETS EGL_gl4all LIBRARY DESTINATION lib NAMELINK_SKIP)
# Not installed into glvnd's egl_vendor.d: GL4ALL's EGL only serves desktop GL, so
# it is opted into per program (gl4all --egl) to keep GLES apps on the system EGL.
install(FILES ${CMAKE_BINARY_DIR}/egl_vendor.json.install DESTINATION share/gl4all
  RENAME egl_vendor.json)
install(CODE "
  set(d \"\$ENV{DESTDIR}${GL4ALL_LIBDIR}\")
  foreach(alias libGL.so libOpenGL.so.0 libOpenGL.so libGLX.so.0 libGLX.so)
    execute_process(COMMAND ${CMAKE_COMMAND} -E create_symlink libGL.so.1 \${d}/\${alias})
  endforeach()
")
install(TARGETS gl4all-info RUNTIME DESTINATION bin)
install(PROGRAMS ${CMAKE_BINARY_DIR}/install/gl4all ${CMAKE_BINARY_DIR}/install/gl4all-selftest
        DESTINATION bin)
install(DIRECTORY include/ DESTINATION include)
endif()
install(FILES README.md COPYING COPYING.LESSER THIRD_PARTY_NOTICES docs/esprobe-mali-g77.txt
        DESTINATION share/doc/gl4all OPTIONAL)

if(GL4ALL_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

# third-party license texts, kept with their components
if(GL4ALL_FETCH_GLSLANG)
  install(FILES ${glslang_SOURCE_DIR}/LICENSE.txt DESTINATION share/doc/gl4all/third_party/glslang)
endif()
install(FILES third_party/SPIRV-Cross/LICENSE third_party/SPIRV-Cross/LICENSES/MIT.txt
              third_party/SPIRV-Cross/LICENSES/Apache-2.0.txt
              third_party/SPIRV-Cross/LICENSES/LicenseRef-KhronosFreeUse.txt
        DESTINATION share/doc/gl4all/third_party/SPIRV-Cross)
install(FILES third_party/khronos/LICENSES/Apache-2.0.txt third_party/khronos/LICENSES/MIT.txt
              third_party/khronos/LICENSES/README third_party/khronos/VERSIONS
        DESTINATION share/doc/gl4all/third_party/khronos)
