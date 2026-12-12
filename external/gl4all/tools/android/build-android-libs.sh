#!/usr/bin/env bash
# SPDX-License-Identifier: LGPL-3.0-or-later
#
# Builds libgl4all.so for Android apps with the NDK, for each ABI, checks it and
# packages dist/gl4all-<version>-android.zip:
#
#   jniLibs/<abi>/libgl4all.so   stripped; needs only libc/libm/libdl (static libc++,
#                                glslang built in), 16 KB aligned on 64-bit
#   include/GL4ALL/gl4all.h      the native API (see README "In Android apps")
#   licenses/                    GL4ALL, glslang, SPIRV-Cross, Khronos (ship with the APK)
#   BUILD-ANDROID.md, ci/        this recipe
#
# Usage:  tools/android/build-android-libs.sh   (in Termux: bash tools/android/...)
# Environment:
#   ANDROID_NDK      NDK directory (also ANDROID_NDK_HOME / ANDROID_NDK_ROOT); tested r28c
#   ABIS             default "arm64-v8a armeabi-v7a" (x86_64 / x86 also work)
#   ANDROID_API      minimum API level, default 26
#   OUT              output directory, default <src>/dist
#   BUILD_ROOT       build directories, default <src>/build-android
#   GLSLANG_SOURCE   local glslang checkout instead of downloading (offline builds)
#   TOOLCHAIN_FILE   CMake toolchain file, default $ANDROID_NDK/build/cmake/android.toolchain.cmake
#                    (on an Android/Termux host: a wrapper, see BUILD-ANDROID.md)
# Needs cmake >= 3.20, ninja, python3, zip, and network access to github.com
# (glslang source, pinned by SHA-256) unless GLSLANG_SOURCE is set.
set -euo pipefail

SRC=$(cd "$(dirname "$0")/../.." && pwd)
NDK=${ANDROID_NDK:-${ANDROID_NDK_HOME:-${ANDROID_NDK_ROOT:-}}}
ABIS=${ABIS:-"arm64-v8a armeabi-v7a"}
API=${ANDROID_API:-26}
OUT=${OUT:-$SRC/dist}
BUILD_ROOT=${BUILD_ROOT:-$SRC/build-android}
TOOLCHAIN_FILE=${TOOLCHAIN_FILE:-$NDK/build/cmake/android.toolchain.cmake}

[ -n "$NDK" ] && [ -f "$NDK/build/cmake/android.toolchain.cmake" ] ||
    { echo "set ANDROID_NDK to the NDK directory" >&2; exit 1; }
for t in cmake ninja python3 zip; do
    command -v $t >/dev/null || { echo "missing tool: $t" >&2; exit 1; }
done
VERSION=$(sed -n 's/^project(GL4ALL VERSION \([0-9.]*\).*/\1/p' "$SRC/CMakeLists.txt")
NDK_REV=$(sed -n 's/^Pkg.Revision = //p' "$NDK/source.properties" 2>/dev/null || echo unknown)
TOOLS=$(ls -d "$NDK"/toolchains/llvm/prebuilt/*/bin | head -1)
STRIP=$TOOLS/llvm-strip
READELF=$TOOLS/llvm-readelf
echo "== GL4ALL $VERSION, NDK $NDK_REV, API $API, ABIs: $ABIS"

PKG=gl4all-$VERSION-android
STAGE=$BUILD_ROOT/$PKG
rm -rf "$STAGE"
mkdir -p "$STAGE/jniLibs" "$OUT"
EXTRA=()
[ -n "${GLSLANG_SOURCE:-}" ] && EXTRA+=(-DFETCHCONTENT_SOURCE_DIR_GLSLANG="$GLSLANG_SOURCE")

for abi in $ABIS; do
    B=$BUILD_ROOT/$abi
    echo "== $abi"
    cmake -S "$SRC" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN_FILE" \
        -DANDROID_ABI="$abi" -DANDROID_PLATFORM="android-$API" -DANDROID_STL=c++_static \
        -DGL4ALL_ANDROID_APP=ON -DGL4ALL_BUILD_TESTS=OFF -DCMAKE_BUILD_TYPE=Release \
        "${EXTRA[@]}" >/dev/null
    ninja -C "$B" GL
    mkdir -p "$STAGE/jniLibs/$abi"
    "$STRIP" --strip-unneeded -o "$STAGE/jniLibs/$abi/libgl4all.so" "$B/libgl4all.so"
    # what an APK needs: system libraries only, nothing newer than the minimum API
    L=$STAGE/jniLibs/$abi/libgl4all.so
    needed=$("$READELF" -d "$L" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | sort | tr '\n' ' ')
    [ "$needed" = "libc.so libdl.so libm.so " ] ||
        { echo "unexpected dependencies: $needed" >&2; exit 1; }
    if "$READELF" -lW "$L" | grep -q ' TLS '; then
        [ "$API" -ge 29 ] || { echo "native TLS segment, needs API 29+" >&2; exit 1; }
    fi
    echo "   libgl4all.so: $(wc -c < "$L") bytes, needs: $needed"
done

# header and license texts, as installed by the build
cmake --install "$BUILD_ROOT/$(echo $ABIS | cut -d' ' -f1)" --prefix "$BUILD_ROOT/install" >/dev/null
mkdir -p "$STAGE/include" "$STAGE/licenses" "$STAGE/ci"
cp -r "$BUILD_ROOT/install/include/GL4ALL" "$STAGE/include/"
D=$BUILD_ROOT/install/share/doc/gl4all
cp "$D/COPYING" "$D/COPYING.LESSER" "$D/THIRD_PARTY_NOTICES" "$STAGE/licenses/"
cp -r "$D/third_party" "$STAGE/licenses/"
cp "$SRC/tools/android/BUILD-ANDROID.md" "$STAGE/"
cp "$SRC/tools/android/build-android-libs.sh" "$SRC/tools/android/github-actions-android.yml" \
   "$SRC/tools/android/setup-ndk-termux.sh" "$STAGE/ci/"
cat > "$STAGE/BUILD-INFO.txt" <<EOF
GL4ALL $VERSION Android libraries
NDK $NDK_REV, minimum API $API, ABIs: $ABIS, static libc++, glslang 16.7.0 built in
EOF
rm -f "$OUT/$PKG.zip"
(cd "$BUILD_ROOT" && zip -qr9 "$OUT/$PKG.zip" "$PKG")
echo "== done: $OUT/$PKG.zip"
