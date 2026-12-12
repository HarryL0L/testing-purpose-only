cmake_minimum_required(VERSION 3.22)
project(lwjgl_launcher_native C)

set(CMAKE_C_STANDARD 11)

# libgamebridge.so: JNI side of the :game process (GL test scenes, JVM launcher).
# GL4ALL (libgl4all.so, see docs/BUILDING.md) and the Java runtime are loaded at run
# time with dlopen, so the APK builds and the launcher starts when either is missing.
add_library(gamebridge SHARED
    gamebridge.c
    gl4all_loader.c
    jvm_launcher.c
    test_scenes.c)
target_include_directories(gamebridge PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    third_party/gl4all/include
    third_party/khronos/include)
target_compile_options(gamebridge PRIVATE -Wall -Wextra -Wno-unused-parameter -fvisibility=hidden)
target_link_libraries(gamebridge PRIVATE android log dl)
