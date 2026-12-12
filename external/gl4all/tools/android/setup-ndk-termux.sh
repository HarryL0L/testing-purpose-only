#!/data/data/com.termux/files/usr/bin/bash
# SPDX-License-Identifier: LGPL-3.0-or-later
#
# Makes the official (x86_64-only) Android NDK usable on an aarch64 Termux host, so
# tools/android/build-android-libs.sh can run on a phone:
#   - toolchains/llvm/prebuilt/linux-x86_64/bin gets wrappers around Termux's LLVM
#     (clang with the NDK's runtime libraries; clang++ links the NDK's static libc++
#     for -static-libstdc++, which Termux's clang otherwise replaces by -lc++_shared)
#   - <NDK>/termux-toolchain.cmake runs the NDK's android.toolchain.cmake with the host
#     reported as Linux (the NDK only knows Linux/Darwin/Windows hosts)
# The NDK's own files are not modified. Needs: pkg install clang lld llvm cmake ninja.
#
#   tools/android/setup-ndk-termux.sh <ndk-dir>
#   TOOLCHAIN_FILE=<ndk-dir>/termux-toolchain.cmake ANDROID_NDK=<ndk-dir> \
#       tools/android/build-android-libs.sh
#
# A zip from https://dl.google.com/android/repository/android-ndk-r28c-linux.zip needs
# only build/, meta/, source.properties, the sysroot and lib/clang/*/lib/linux/ of
# toolchains/llvm/prebuilt/linux-x86_64 extracted.
set -euo pipefail
NDK=$(cd "${1:?usage: $0 <ndk-dir>}" && pwd)
P=$NDK/toolchains/llvm/prebuilt/linux-x86_64
CLANG_VER=$(ls "$P/lib/clang" | head -1)
T=${PREFIX:-/data/data/com.termux/files/usr}
# clang's own headers, the NDK's target runtime libraries
RES=$NDK/termux-clang-resource
rm -rf "$RES"
mkdir -p "$RES" "$P/bin"
ln -s "$("$T/bin/clang" -print-resource-dir)/include" "$RES/include"
ln -s "$P/lib/clang/$CLANG_VER/lib" "$RES/lib"
cat > "$P/bin/clang" <<EOF
#!$T/bin/sh
exec $T/bin/clang -resource-dir $RES "\$@"
EOF
cat > "$P/bin/clang++" <<EOF
#!$T/bin/sh
static=0; link=1
for a in "\$@"; do
  case "\$a" in -static-libstdc++) static=1 ;; -c|-S|-E|-M|-MM) link=0 ;; esac
done
if [ \$static = 1 ] && [ \$link = 1 ]; then
  exec $T/bin/clang++ -resource-dir $RES "\$@" -nostdlib++ -Wl,-Bstatic -lc++_static -lc++abi -Wl,-Bdynamic
fi
exec $T/bin/clang++ -resource-dir $RES "\$@"
EOF
chmod 755 "$P/bin/clang" "$P/bin/clang++"
for t in ld.lld lld llvm-ar llvm-ranlib llvm-strip llvm-nm llvm-objdump llvm-objcopy llvm-readelf llvm-readobj; do
    ln -sf "$T/bin/$t" "$P/bin/$t"
done
cat > "$NDK/termux-toolchain.cmake" <<EOF
set(CMAKE_HOST_SYSTEM_NAME Linux)
include($NDK/build/cmake/android.toolchain.cmake)
EOF
echo "ready: TOOLCHAIN_FILE=$NDK/termux-toolchain.cmake ANDROID_NDK=$NDK"
