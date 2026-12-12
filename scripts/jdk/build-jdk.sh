#!/bin/bash
# Cross-compile an OpenJDK runtime for Android (Bionic) with the NDK.
#
#   scripts/jdk/build-jdk.sh <arch> [workdir]
#     arch:    arm64 | arm
#     workdir: where sources and builds go (default: ./build-jdk)
#
# Needs: Android NDK (ANDROID_NDK_HOME, or ANDROID_HOME/ndk/<ver>), a boot JDK 21
# (BOOT_JDK, default /usr/lib/jvm/java-21-openjdk-amd64), host clang, and the
# X11/CUPS/fontconfig/ALSA development headers (configure wants them even for a
# headless build; nothing links against them).
# Output: <workdir>/jdk21-android-<arch>.tar.xz holding a jlink'ed runtime.
set -euo pipefail
unset JAVA_TOOL_OPTIONS _JAVA_OPTIONS

ARCH=${1:?arch: arm64 or arm}
WORK=$(realpath -m "${2:-build-jdk}")
HERE=$(cd "$(dirname "$0")" && pwd)
API=26
JDK_VER=21.0.13.0.3-ga
JDK_DIR=jdk-21.0.13.0.3+1
JDK_URL=https://openjdk-sources.osci.io/openjdk21/openjdk-$JDK_VER.tar.xz
JDK_SHA256=6e0de591fce7d14a6d7795b60ce16ece1459c55fe65b7049cbc8e7c7035958b2
BOOT_JDK=${BOOT_JDK:-/usr/lib/jvm/java-21-openjdk-amd64}
JOBS=${JOBS:-$(nproc)}

NDK=${ANDROID_NDK_HOME:-}
if [ -z "$NDK" ]; then NDK=$(ls -d "${ANDROID_HOME:-/opt/android-sdk}"/ndk/* | sort -V | tail -1); fi
NDKB=$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin
case $ARCH in
  arm64) TRIPLE=aarch64-linux-android; CCP=aarch64-linux-android$API; EXTRA_CONF=() ;;
  arm)   TRIPLE=armv7a-linux-androideabi; CCP=armv7a-linux-androideabi$API
         # armeabi-v7a: ARMv7-A, Thumb-2, soft-float calls with VFP
         EXTRA_CONF=(--with-abi-profile=arm-vfp-sflt) ;;
  *) echo "unknown arch $ARCH" >&2; exit 1 ;;
esac

mkdir -p "$WORK" && cd "$WORK"

# 1. Source: the full upstream tarball (Debian's strips bundled zlib/giflib/libpng/harfbuzz).
if [ ! -d "$JDK_DIR" ]; then
  [ -f "openjdk-$JDK_VER.tar.xz" ] || curl -fL --retry 3 -o "openjdk-$JDK_VER.tar.xz" "$JDK_URL"
  echo "$JDK_SHA256  openjdk-$JDK_VER.tar.xz" | sha256sum -c -
  tar xf "openjdk-$JDK_VER.tar.xz"
  for p in "$HERE"/patches/jdk21/*.patch; do patch -d "$JDK_DIR" -p1 < "$p"; done
fi

# 2. Configure-time stand-ins: headers copied from the host, an empty libasound,
#    and empty libpthread/librt (Bionic has both in libc).
D=$WORK/deps-$ARCH
if [ ! -f "$D/lib/libasound.so" ]; then
  mkdir -p "$D/include" "$D/lib"
  for h in X11 cups alsa fontconfig; do cp -r "/usr/include/$h" "$D/include/"; done
  echo 'void __stub_asound(void){}' > "$D/stub.c"
  "$NDKB/$CCP-clang" -shared -fPIC -Wl,-soname,libasound.so -o "$D/lib/libasound.so" "$D/stub.c"
  "$NDKB/llvm-ar" rc "$D/lib/libpthread.a"
  "$NDKB/llvm-ar" rc "$D/lib/librt.a"
fi

# 3. Configure + build.
B=$WORK/build-$ARCH
mkdir -p "$B" && cd "$B"
if [ ! -f spec.gmk ]; then
  bash "$WORK/$JDK_DIR/configure" \
    --openjdk-target=$TRIPLE --with-toolchain-type=clang \
    CC="$NDKB/$CCP-clang" CXX="$NDKB/$CCP-clang++" \
    AR="$NDKB/llvm-ar" NM="$NDKB/llvm-nm" OBJCOPY="$NDKB/llvm-objcopy" \
    STRIP="$NDKB/llvm-strip" READELF="$NDKB/llvm-readelf" \
    BUILD_CC=clang BUILD_CXX=clang++ \
    --with-boot-jdk="$BOOT_JDK" \
    --with-jvm-variants=server --with-debug-level=release --with-native-debug-symbols=none \
    --enable-headless-only --disable-warnings-as-errors --disable-precompiled-headers \
    --with-zlib=bundled --with-libjpeg=bundled --with-giflib=bundled --with-libpng=bundled \
    --with-lcms=bundled --with-harfbuzz=bundled --with-freetype=bundled \
    --with-cups-include="$D/include" --with-fontconfig-include="$D/include" \
    --with-alsa-include="$D/include" --with-alsa-lib="$D/lib" \
    --x-includes="$D/include" --x-libraries="$D/lib" \
    --with-version-opt=lwjgllauncher \
    --with-extra-cflags="-fPIC -DANDROID" --with-extra-cxxflags="-fPIC -DANDROID" \
    --with-extra-ldflags="-L$D/lib -Wl,--undefined-version" \
    "${EXTRA_CONF[@]}"
  # No Serviceability Agent: it needs glibc's core-file structs, and the launcher
  # doesn't ship it. configure has no switch for it.
  sed -i 's/^INCLUDE_SA=true/INCLUDE_SA=false/' spec.gmk
fi
make JOBS="$JOBS" images

# 4. Runtime image: jlink (the host one from the build JDK) with what games and
#    the launcher need. --strip-debug would run the host objcopy on arm64 files,
#    and the native libraries carry no debug info anyway.
MODS=java.se,jdk.unsupported,jdk.crypto.ec,jdk.crypto.cryptoki,jdk.zipfs,jdk.net,jdk.naming.dns
MODS=$MODS,jdk.localedata,jdk.charsets,jdk.management,jdk.httpserver,jdk.random
MODS=$MODS,jdk.security.auth,jdk.security.jgss,jdk.attach,jdk.jdwp.agent
RT=$WORK/runtime-$ARCH
rm -rf "$RT"
"$B/buildjdk/jdk/bin/jlink" --module-path "$B/images/jdk/jmods" --add-modules "$MODS" \
  --strip-java-debug-attributes --no-header-files --no-man-pages --compress=zip-6 --output "$RT"
# javax.sound's ALSA backend: Android has no libasound (games use OpenAL).
rm -f "$RT/lib/libjsound.so"
tar -C "$RT" -cJf "$WORK/jdk21-android-$ARCH.tar.xz" .
echo "runtime: $WORK/jdk21-android-$ARCH.tar.xz ($(du -sh "$RT" | cut -f1) unpacked)"
