find_package(Threads REQUIRED)
set(TEST_COMMON common/harness.c)
function(gl4a_test name)
  add_executable(${name} ${name}.c ${TEST_COMMON})
  target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR}/include ${KHRONOS}/include common)
  target_compile_definitions(${name} PRIVATE GL_GLEXT_PROTOTYPES=1)
  target_link_libraries(${name} PRIVATE GL m)
  add_test(NAME ${name} COMMAND ${name})
  set_tests_properties(${name} PROPERTIES ENVIRONMENT "LD_LIBRARY_PATH=${CMAKE_BINARY_DIR}" SKIP_RETURN_CODE 77)
  # installed for gl4all-selftest
  install(TARGETS ${name} RUNTIME DESTINATION libexec/gl4all/tests)
endfunction()

gl4a_test(t_basic)
gl4a_test(t_shaders)
gl4a_test(t_draw)
gl4a_test(t_textures)
gl4a_test(t_contexts)
gl4a_test(t_extensions)
gl4a_test(t_gl45)
gl4a_test(t_compat)
gl4a_test(t_android_window)
target_link_libraries(t_android_window PRIVATE ${CMAKE_DL_LIBS} Threads::Threads)
target_include_directories(t_compat PRIVATE ${CMAKE_SOURCE_DIR}/src ${GEN_DIR})
target_include_directories(t_extensions PRIVATE ${GEN_DIR})
target_link_libraries(t_contexts PRIVATE Threads::Threads)
# Portability gate: every GLSL ES shader GL4ALL generates (and its internal
# shaders) must pass glslang's ES validation, for ES 3.2 and ES 3.1 output.
foreach(t t_shaders t_draw t_textures t_gl45)
  add_test(NAME ${t}_strict_es32 COMMAND ${t})
  set_tests_properties(${t}_strict_es32 PROPERTIES ENVIRONMENT
    "LD_LIBRARY_PATH=${CMAKE_BINARY_DIR};GL4ALL_VALIDATE_ESSL=2;GL4ALL_SHADER_CACHE=0")
  add_test(NAME ${t}_strict_es31 COMMAND ${t})
  set_tests_properties(${t}_strict_es31 PROPERTIES ENVIRONMENT
    "LD_LIBRARY_PATH=${CMAKE_BINARY_DIR};GL4ALL_VALIDATE_ESSL=2;GL4ALL_SHADER_CACHE=0;GL4ALL_ES_VERSION=3.1")
endforeach()
# the CPU fallbacks of the compute-shader emulations
add_test(NAME t_draw_cpu COMMAND t_draw)
set_tests_properties(t_draw_cpu PROPERTIES ENVIRONMENT
                     "LD_LIBRARY_PATH=${CMAKE_BINARY_DIR};GL4ALL_COMPUTE_EMULATION=0")

if(GL4ALL_GLX)
  add_executable(t_glx t_glx.c)
  target_include_directories(t_glx PRIVATE ${KHRONOS}/include ${X11_INCLUDE_DIR})
  target_link_libraries(t_glx PRIVATE GL ${X11_LIBRARIES})
  add_test(NAME t_glx COMMAND t_glx)
  install(TARGETS t_glx RUNTIME DESTINATION libexec/gl4all/tests)
  set_tests_properties(t_glx PROPERTIES ENVIRONMENT "LD_LIBRARY_PATH=${CMAKE_BINARY_DIR}" SKIP_RETURN_CODE 77)
endif()

# Optional toolkit test (needs SDL2 and an X server).
find_package(PkgConfig QUIET)
if(GL4ALL_GLX AND PKG_CONFIG_FOUND)
  pkg_check_modules(SDL2 QUIET sdl2)
  if(SDL2_FOUND)
    add_executable(sdl2_core apps/sdl2_core.c)
    target_include_directories(sdl2_core PRIVATE ${KHRONOS}/include ${SDL2_INCLUDE_DIRS})
    target_link_libraries(sdl2_core PRIVATE ${SDL2_LINK_LIBRARIES} m)
    add_test(NAME sdl2_core COMMAND sdl2_core 60)
    set_tests_properties(sdl2_core PROPERTIES ENVIRONMENT "LD_LIBRARY_PATH=${CMAKE_BINARY_DIR}" SKIP_RETURN_CODE 77)
  endif()
endif()

find_library(GLUT_LIB glut)
if(GL4ALL_GLX AND GLUT_LIB)
  add_executable(glut_core apps/glut_core.c)
  target_include_directories(glut_core PRIVATE ${KHRONOS}/include)
  target_link_libraries(glut_core PRIVATE ${GLUT_LIB})
  add_test(NAME glut_core COMMAND glut_core)
  set_tests_properties(glut_core PROPERTIES ENVIRONMENT "LD_LIBRARY_PATH=${CMAKE_BINARY_DIR}" SKIP_RETURN_CODE 77)
endif()

find_package(Python3 COMPONENTS Interpreter)
if(GL4ALL_GLX AND Python3_FOUND)
  add_test(NAME pyopengl_core COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/apps/pyopengl_core.py)
  set_tests_properties(pyopengl_core PROPERTIES ENVIRONMENT "LD_LIBRARY_PATH=${CMAKE_BINARY_DIR}" SKIP_RETURN_CODE 77)
endif()

# The same toolkit programs through Termux's glvnd with GL4ALL as GLX vendor.
set(GLVND_ENV "LD_LIBRARY_PATH=${CMAKE_BINARY_DIR}/glvnd;__GLX_VENDOR_LIBRARY_NAME=gl4all")
foreach(t sdl2_core glut_core)
  if(TARGET ${t})
    add_test(NAME ${t}_glvnd COMMAND ${t})
    set_tests_properties(${t}_glvnd PROPERTIES ENVIRONMENT "${GLVND_ENV}" SKIP_RETURN_CODE 77)
  endif()
endforeach()
if(GL4ALL_GLX AND Python3_FOUND)
  add_test(NAME pyopengl_core_glvnd COMMAND Python3::Interpreter ${CMAKE_CURRENT_SOURCE_DIR}/apps/pyopengl_core.py)
  set_tests_properties(pyopengl_core_glvnd PROPERTIES ENVIRONMENT "${GLVND_ENV}" SKIP_RETURN_CODE 77)
endif()

# EGL front-end through glvnd's libEGL (surfaceless part runs headless).
find_library(GLVND_EGL_LIB EGL)
if(GLVND_EGL_LIB AND GL4ALL_GLX)
  add_executable(egl_core apps/egl_core.c)
  target_include_directories(egl_core PRIVATE ${KHRONOS}/include ${X11_INCLUDE_DIR})
  target_link_libraries(egl_core PRIVATE ${GLVND_EGL_LIB} ${X11_LIBRARIES})
  add_dependencies(egl_core EGL_gl4all)
  set(EGLVND_ENV "__EGL_VENDOR_LIBRARY_FILENAMES=${CMAKE_BINARY_DIR}/glvnd/egl_vendor.json")
  add_test(NAME egl_core COMMAND egl_core)
  set_tests_properties(egl_core PROPERTIES ENVIRONMENT "${EGLVND_ENV}")
  if(TARGET sdl2_core)
    add_test(NAME sdl2_core_egl COMMAND sdl2_core 60)
    set_tests_properties(sdl2_core_egl PROPERTIES SKIP_RETURN_CODE 77
      ENVIRONMENT "${EGLVND_ENV};SDL_VIDEO_X11_FORCE_EGL=1")
  endif()
endif()

# EGL on the Wayland platform (starts a headless weston when none is running).
find_library(GLVND_GLES_LIB GLESv2)
find_program(WAYLAND_SCANNER wayland-scanner)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
pkg_get_variable(WESTON_PROTOCOLS_DIR libweston-16-protocols pkgdatadir)
set(WESTON_CAPTURE_XML ${WESTON_PROTOCOLS_DIR}/weston-output-capture.xml)
if(GLVND_EGL_LIB AND GLVND_GLES_LIB AND GL4ALL_WAYLAND AND WAYLAND_SCANNER AND WAYLAND_PROTOCOLS_DIR
   AND EXISTS ${WESTON_CAPTURE_XML})
  set(WL_GEN ${CMAKE_CURRENT_BINARY_DIR}/wayland)
  set(WL_PROTOS xdg-shell ${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell/xdg-shell.xml
                weston-output-capture ${WESTON_CAPTURE_XML})
  set(WL_GEN_SRC)
  while(WL_PROTOS)
    list(POP_FRONT WL_PROTOS proto xml)
    add_custom_command(
      OUTPUT ${WL_GEN}/${proto}-client-protocol.h ${WL_GEN}/${proto}-protocol.c
      COMMAND ${CMAKE_COMMAND} -E make_directory ${WL_GEN}
      COMMAND ${WAYLAND_SCANNER} client-header ${xml} ${WL_GEN}/${proto}-client-protocol.h
      COMMAND ${WAYLAND_SCANNER} private-code ${xml} ${WL_GEN}/${proto}-protocol.c
      DEPENDS ${xml})
    list(APPEND WL_GEN_SRC ${WL_GEN}/${proto}-client-protocol.h ${WL_GEN}/${proto}-protocol.c)
  endwhile()
  add_executable(egl_wayland apps/egl_wayland.c ${WL_GEN_SRC})
  target_include_directories(egl_wayland PRIVATE ${KHRONOS}/include ${WL_GEN})
  target_link_libraries(egl_wayland PRIVATE ${GLVND_EGL_LIB} ${GLVND_GLES_LIB} PkgConfig::WAYLAND)
  add_dependencies(egl_wayland EGL_gl4all)
  add_test(NAME egl_wayland COMMAND egl_wayland)
  set_tests_properties(egl_wayland PROPERTIES SKIP_RETURN_CODE 77 ENVIRONMENT
    "__EGL_VENDOR_LIBRARY_FILENAMES=${CMAKE_BINARY_DIR}/glvnd/egl_vendor.json")
endif()

# Portable copies of the tests (gl4all-tests package): contexts through EGL and GL
# through glvnd's libOpenGL, so they run on any OpenGL implementation that glvnd or
# LD_LIBRARY_PATH selects. t_contexts tests GL4ALL's own API and is left out.
find_library(GLVND_OPENGL OpenGL)
find_library(GLVND_EGL EGL)
find_library(GLVND_GLX GLX)
if(GLVND_OPENGL AND GLVND_EGL)
  foreach(t t_basic t_shaders t_draw t_textures t_extensions t_gl45 t_compat)
    string(REPLACE "t_" "pt_" pt ${t})
    add_executable(${pt} ${t}.c ${TEST_COMMON})
    target_include_directories(${pt} PRIVATE ${CMAKE_SOURCE_DIR}/include ${KHRONOS}/include common
                               ${CMAKE_SOURCE_DIR}/src ${GEN_DIR})
    target_compile_definitions(${pt} PRIVATE GL_GLEXT_PROTOTYPES=1 T_PORTABLE=1)
    # messages name tests/t_*.c, not the build machine's paths
    target_compile_options(${pt} PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=)
    target_link_libraries(${pt} PRIVATE ${GLVND_EGL} ${GLVND_OPENGL} m)
    add_dependencies(${pt} gl4a_objs) # generated headers
  endforeach()
  if(GL4ALL_GLX AND GLVND_GLX)
    add_executable(pt_glx t_glx.c)
    target_compile_options(pt_glx PRIVATE -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/=)
    target_include_directories(pt_glx PRIVATE ${KHRONOS}/include ${X11_INCLUDE_DIR})
    target_link_libraries(pt_glx PRIVATE ${GLVND_GLX} ${GLVND_OPENGL} ${X11_LIBRARIES})
  endif()
endif()
