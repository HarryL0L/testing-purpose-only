#!/bin/bash
# Build nsensors against an Android 17 image's libraries:
#
#   GFX_WORK=... build.sh OUT ROOT CRT
#
# as gfx/build.sh does, which has to have run: its headers are used, from its
# GFX_WORK.
set -euo pipefail
OUT=$(realpath -m "$1"); ROOT=$(realpath "$2"); CRT=$(realpath "$3")
HERE=$(cd "$(dirname "$0")" && pwd)
TAG=${TAG:-android-17.0.0_r1}
CLANG=${CLANG:-clang++-20}
W=$(realpath "$GFX_WORK")
G=https://android.googlesource.com/platform/hardware/interfaces/+archive/refs/tags/$TAG
mkdir -p "$OUT"
cd "$W"
get() {  # dir path
  [ -e "$1/.done" ] && return
  rm -rf "${W:?}/$1" && mkdir -p "$1"
  curl -sSfL --retry 3 "$G/$2.tar.gz" | tar xz -C "$1"
  touch "$1/.done"
}
get hi_sensors sensors/aidl
get hi_fmq common/fmq/aidl
if [ ! -e gen_sensors/.done ]; then
  rm -rf "$W/gen_sensors" && mkdir -p gen_sensors/h gen_sensors/src
  SE=hi_sensors/aidl_api/android.hardware.sensors/3
  FQ=hi_fmq/aidl_api/android.hardware.common.fmq/1
  HC=hi_hcommon/aidl_api/android.hardware.common/2
  for d in "$SE:3" "$FQ:1"; do
    dir=${d%:*}; ver=${d##*:}; hash=$(tail -1 "$dir/.hash")
    find "$dir" -name '*.aidl' | while read -r f; do
      bt/android-15/aidl --lang=ndk --structured --stability=vintf --version="$ver" --hash="$hash" \
        -I$SE -I$FQ -I$HC -o gen_sensors/src -h gen_sensors/h "$f"
    done
  done
  touch gen_sensors/.done
fi
S=$ROOT/system/lib64
$CLANG --target=aarch64-linux-android35 -std=gnu++20 -fPIC -O2 -fno-exceptions -fno-rtti \
  -Wall -Wno-deprecated-declarations -nostdinc -nostdinc++ \
  -isystem "$W/cxx_aarch64/c++/v1" -isystem "$W/cxx" -isystem "$($CLANG -print-resource-dir)/include" \
  -isystem "$W/bionic_inc" -isystem "$W/bionic_uapi" -isystem "$W/bionic_uapi/asm-arm64" \
  -isystem "$W/bionic_auapi" -I"$W/gen_sensors/h" -I"$W/gen/h" -I"$W/binder_ndk/include_cpp" \
  -I"$W/binder_ndk/include_ndk" -I"$W/binder_ndk/include_platform" -I"$W/liblog_inc" \
  -c "$HERE/nsensors.cpp" -o "$W/obj/nsensors.o"
$CLANG --target=aarch64-linux-android35 -fuse-ld=lld -nostdlib -Wl,--allow-shlib-undefined -Wl,-s \
  -Wl,-z,max-page-size=16384 -Wl,--dynamic-linker=/system/bin/linker64 \
  -L"$ROOT/apex/com.android.runtime/lib64/bionic" -L"$S" -pie \
  "$CRT/crtbegin_dynamic.o" "$W/obj/nsensors.o" "$CRT/crtend_android.o" -o "$OUT/nsensors" \
  "$S/android.hardware.sensors-V3-ndk.so" "$S/android.hardware.common.fmq-V1-ndk.so" \
  "$S/android.hardware.common-V2-ndk.so" -lbinder_ndk -llog "$S/libc++.so" -lc -lm -ldl
ls -la "$OUT/nsensors"
