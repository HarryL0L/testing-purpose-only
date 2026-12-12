#!/data/data/com.termux/files/usr/bin/bash
# SPDX-License-Identifier: LGPL-3.0-or-later
#
# Cross-compiles GL4ALL for 32-bit Android (armv7, Termux "arm") from an aarch64
# Termux, and optionally packages it as a .deb.
#
#   tools/cross/build-arm.sh [--deb] [--clean]
#
# Environment:
#   GL4ALL_ARM_WORK    dependency/sysroot directory   (default: <src>/build-arm-deps)
#   GL4ALL_ARM_BUILD   build directory                (default: <src>/build-arm)
#   GL4ALL_ARM_SYSLIB  directory with 32-bit Android libc.so, libm.so, libdl.so
#                      (default: /system/lib; on a 64-bit-only device, pull them
#                      from a 32-bit phone with `adb pull /system/lib/libc.so` etc.)
#   TERMUX_MIRROR      Termux apt root                (default: packages-cf.termux.dev)
#
# The arm builds of the dependencies come from Termux's own repository; nothing is
# installed into $PREFIX. Native ELF TLS is turned off (GL4ALL_NATIVE_TLS=OFF) so the
# result also loads on Android 7-9.
set -euo pipefail

SRC=$(cd "$(dirname "$0")/../.." && pwd)
WORK=${GL4ALL_ARM_WORK:-$SRC/build-arm-deps}
BUILD=${GL4ALL_ARM_BUILD:-$SRC/build-arm}
SYSLIB=${GL4ALL_ARM_SYSLIB:-/system/lib}
MIRROR=${TERMUX_MIRROR:-https://packages-cf.termux.dev/apt}
TERMUX_USR=/data/data/com.termux/files/usr
API=24
DEB=0
for a in "$@"; do
    case $a in
    --deb) DEB=1 ;;
    --clean) rm -rf "$WORK" "$BUILD" ;;
    *) echo "usage: $0 [--deb] [--clean]" >&2; exit 2 ;;
    esac
done

for t in clang lld cmake ninja python3 curl ar tar; do
    command -v $t >/dev/null || { echo "missing tool: $t (pkg install clang lld cmake ninja python curl binutils)" >&2; exit 1; }
done
if [ $DEB = 1 ]; then
    for t in dpkg-deb patchelf llvm-strip; do
        command -v $t >/dev/null || { echo "missing tool: $t (pkg install dpkg patchelf llvm)" >&2; exit 1; }
    done
fi
for l in libc.so libm.so libdl.so; do
    [ -e "$SYSLIB/$l" ] || { echo "no 32-bit $l in $SYSLIB (set GL4ALL_ARM_SYSLIB)" >&2; exit 1; }
done

ROOT=$WORK/root                  # extracted arm packages
USR=$ROOT$TERMUX_USR
SYSROOT=$WORK/sysroot
RES=$WORK/clang-resource
mkdir -p "$WORK/debs" "$ROOT"

# ---------------------------------------------------------------- dependencies
PKGS="ndk-sysroot libc++ libcompiler-rt glslang spirv-tools libx11 libxext libxcb libsm libice
      libwayland xorgproto libandroid-shmem"
if [ ! -e "$WORK/.deps-done" ]; then
    echo "== fetching the arm package index"
    curl -fsSL "$MIRROR/termux-main/dists/stable/main/binary-arm/Packages" -o "$WORK/Packages"
    python3 -I - "$WORK/Packages" $PKGS > "$WORK/files.txt" <<'EOF'
import re, sys
pk = {}
for blk in open(sys.argv[1]).read().split('\n\n'):
    d = dict(l.split(': ', 1) for l in blk.split('\n') if ': ' in l and not l.startswith(' '))
    if 'Package' in d:
        pk[d['Package']] = d
want, seen = list(sys.argv[2:]), set()
while want:
    p = want.pop()
    if p in seen:
        continue
    if p not in pk:
        sys.exit('package not in the arm index: ' + p)
    seen.add(p)
    print(pk[p]['Filename'])
    for dep in re.split(r',\s*', pk[p].get('Depends', '')):
        n = dep.split('|')[0].strip().split(' ')[0]
        if n:
            want.append(n)
EOF
    while read -r f; do
        b=$(basename "$f")
        echo "   $b"
        [ -s "$WORK/debs/$b" ] || curl -fsSL "$MIRROR/termux-main/$f" -o "$WORK/debs/$b"
        x=$(mktemp -d "$WORK/x.XXXXXX")
        (cd "$x" && ar x "$WORK/debs/$b" && tar xf data.tar.* -C "$ROOT")
        rm -rf "$x"
    done < "$WORK/files.txt"
    touch "$WORK/.deps-done"
fi

# ---------------------------------------------------------------- sysroot
echo "== preparing the sysroot"
rm -rf "$SYSROOT" "$RES" "$WORK/inc"
mkdir -p "$SYSROOT/usr/lib" "$RES/lib/linux" "$RES/lib/armv7a-unknown-linux-android$API" "$WORK/inc"
cp -a "$USR"/lib/*.so* "$USR"/lib/*.a "$USR"/lib/*.o "$SYSROOT/usr/lib/" 2>/dev/null || true
for l in libc.so libm.so libdl.so; do cp -L "$SYSLIB/$l" "$SYSROOT/usr/lib/"; done
ln -s "$USR/include" "$SYSROOT/usr/include"
# clang's own headers plus the arm compiler-rt builtins
HOST_RES=$(clang -print-resource-dir)
ln -s "$HOST_RES/include" "$RES/include"
BUILTINS=$(find "$USR/lib/clang" -name 'libclang_rt.builtins-arm-android.a' | head -1)
cp "$BUILTINS" "$RES/lib/linux/"
cp "$BUILTINS" "$RES/lib/armv7a-unknown-linux-android$API/libclang_rt.builtins.a"
# glslang/SPIRV-Tools CMake packages name Termux's absolute paths: point them into the
# extracted tree, and give them an include directory of their own (the whole Termux
# include directory ahead of libc++ breaks C++ header ordering).
cp -a "$USR/include/glslang" "$USR/include/spirv-tools" "$WORK/inc/"
for f in "$USR"/lib/cmake/glslang/*.cmake "$USR"/lib/cmake/SPIRV-Tools*/*.cmake; do
    sed -i -e "s|\"$TERMUX_USR/include\"|\"$WORK/inc\"|g" \
           -e "s|\"\${_IMPORT_PREFIX}/include\"|\"$WORK/inc\"|g" \
           -e "s|\"$TERMUX_USR/lib/|\"$SYSROOT/usr/lib/|g" "$f"
done

FLAGS="-mfpu=neon -mfloat-abi=softfp -resource-dir $RES"
# The 32-bit libc.so linked against comes from the build device (often a much newer
# Android). It also exports the unwinder (_Unwind_*, Android 11+ only) and the ARM
# EABI helpers (__aeabi_*, private): link both statically first, as the NDK does, so
# nothing binds to them and the result loads on Android 7+. lld resolves from
# whichever definition it sees first.
STATIC_RT="$RES/lib/linux/libclang_rt.builtins-arm-android.a $SYSROOT/usr/lib/libunwind.a"
LDFLAGS="-fuse-ld=lld -B$SYSROOT/usr/lib -resource-dir $RES -L$SYSROOT/usr/lib $STATIC_RT"
LDFLAGS+=" -Wl,--exclude-libs,libclang_rt.builtins-arm-android.a -Wl,--exclude-libs,libunwind.a"
cat > "$WORK/android-arm.cmake" <<EOF
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR armv7-a)
set(CMAKE_C_COMPILER clang)
set(CMAKE_CXX_COMPILER clang++)
set(CMAKE_C_COMPILER_TARGET armv7a-linux-androideabi$API)
set(CMAKE_CXX_COMPILER_TARGET armv7a-linux-androideabi$API)
set(CMAKE_SYSROOT $SYSROOT)
set(CMAKE_FIND_ROOT_PATH $SYSROOT $USR)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_C_FLAGS_INIT "$FLAGS")
set(CMAKE_CXX_FLAGS_INIT "$FLAGS -stdlib=libc++")
set(CMAKE_EXE_LINKER_FLAGS_INIT "$LDFLAGS -stdlib=libc++")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "$LDFLAGS -stdlib=libc++")
EOF

# ---------------------------------------------------------------- build
echo "== configuring $BUILD"
export PKG_CONFIG_LIBDIR=$USR/lib/pkgconfig:$USR/share/pkgconfig
export PKG_CONFIG_SYSROOT_DIR=$ROOT
cmake -S "$SRC" -B "$BUILD" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$WORK/android-arm.cmake" \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_INSTALL_PREFIX=$TERMUX_USR \
    -DGL4ALL_NATIVE_TLS=OFF -DGL4ALL_GLX=ON -DGL4ALL_WAYLAND=ON \
    -Dglslang_DIR="$USR/lib/cmake/glslang" \
    -DSPIRV-Tools-opt_DIR="$USR/lib/cmake/SPIRV-Tools-opt" \
    -DSPIRV-Tools_DIR="$USR/lib/cmake/SPIRV-Tools" >/dev/null
# what the package ships (the interop tests need SDL2/freeglut, not cross-built here)
TARGETS="GL GLX_gl4all EGL_gl4all gl4all-info"
TARGETS+=" $(ninja -C "$BUILD" -t targets all | grep -oE '^tests/t_[a-z0-9_]+' | sort -u | tr '\n' ' ')"
echo "== building"
ninja -C "$BUILD" $TARGETS
[ $DEB = 1 ] || { echo "== done: $BUILD"; exit 0; }

# ---------------------------------------------------------------- package
VERSION=$(sed -n 's/^project(GL4ALL VERSION \([0-9.]*\).*/\1/p' "$SRC/CMakeLists.txt")
STAGE=$BUILD/pkg
rm -rf "$STAGE"
DESTDIR=$STAGE cmake --install "$BUILD" >/dev/null
find "$STAGE" -type f | while read -r f; do
    head -c 4 "$f" | grep -q 'ELF' || continue
    llvm-strip --strip-unneeded "$f"
    patchelf --set-rpath $TERMUX_USR/lib "$f"   # not the build sysroot
done
mkdir -p "$STAGE/DEBIAN"
cat > "$STAGE/DEBIAN/control" <<EOF
Package: gl4all
Version: $VERSION
Architecture: arm
Maintainer: BullyMaguire-lol
Installed-Size: $(du -sk "$STAGE/data" | cut -f1)
Depends: glslang, libglvnd, libx11, libxext, libxcb, libsm, libice, libwayland, libc++
Section: graphics
Priority: optional
Description: Desktop OpenGL 4.5 (core and compatibility) on the device's OpenGL ES 3.2 driver
 GL4ALL implements OpenGL 4.5 core and compatibility profiles (GLX and EGL, X11 and
 Wayland) on top of the Android OpenGL ES 3.2 driver, as glvnd GLX/EGL vendors and a
 standalone libGL. Run programs with "gl4all <program>"; see
 $TERMUX_USR/share/doc/gl4all/README.md. GL4ALL is LGPL-3.0-or-later; bundled third-party
 code keeps its own licenses (share/doc/gl4all/THIRD_PARTY_NOTICES).
EOF
find "$STAGE" -type d -exec chmod 755 {} +
chmod 644 "$STAGE/DEBIAN/control"
OUT=$BUILD/gl4all_${VERSION}_arm.deb
dpkg-deb --root-owner-group -Zxz -b "$STAGE" "$OUT" >/dev/null
echo "== done: $OUT"
