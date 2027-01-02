#!/bin/bash
# c2phone (Android 17's side of nvideo), against an Android 17 image's libraries:
#
#   build.sh OUT ROOT CRT GFX_WORK
#
# ROOT and CRT as for gfx/build.sh; GFX_WORK is where that one left the headers
# it fetched. This one's own are kept in $NVIDEO_WORK. The app's side
# (nvideo.cpp) is built with the app.
set -euo pipefail
OUT=$(realpath -m "$1"); ROOT=$(realpath "$2"); CRT=$(realpath "$3"); GFX=$(realpath "$4")
HERE=$(cd "$(dirname "$0")" && pwd)
TAG=${TAG:-android-17.0.0_r1}
CLANG=${CLANG:-clang++-20}
W=$(realpath -m "${NVIDEO_WORK:-$OUT/work}")
G=https://android.googlesource.com/platform
mkdir -p "$OUT" "$W"; cd "$W"
get() {  # project dir path
  [ -e "$2/.done" ] && return
  rm -rf "${W:?}/$2" && mkdir -p "$2"
  curl -sSfL --retry 3 "$G/$1/+archive/refs/tags/$TAG/$3.tar.gz" | tar xz -C "$2" 2>/dev/null || [ -n "$(ls "$2")" ]
  touch "$2/.done"
}
get frameworks/av codec2 media/codec2 &
get frameworks/av sf_foundation media/module/foundation &
get frameworks/av bp2 media/module/bufferpool &
get frameworks/av av_include include &
get system/libbase libbase include &
get system/core libutils libutils &
get system/core libsystem_inc libsystem/include &
get system/core libcutils_all libcutils &
get system/libfmq libfmq_inc include &
get hardware/interfaces hi_c2 media/c2/aidl &
get hardware/interfaces hi_bp media/bufferpool/aidl &
get hardware/interfaces hi_fmq common/fmq/aidl &
get frameworks/native nw libs/nativewindow/include &
get frameworks/native nbase libs/nativebase/include &
get frameworks/native arect libs/arect/include &
get hardware/libhardware libhardware_inc include_all &
get system/libhidl hidl_base base/include &
get system/libhidl hidl_transport transport/include &
get system/libhwbinder hwbinder_inc include &
get frameworks/native media_plugin headers/media_plugin &
wait

if [ ! -e gen/.done ]; then
  rm -rf "${W:?}/gen" && mkdir -p gen/h gen/src aidl_stub/android/hardware aidl_stub/android/view
  # framework types, as frameworks/native/aidl declares them
  echo 'package android.hardware; @JavaOnlyStableParcelable @NdkOnlyStableParcelable parcelable HardwareBuffer ndk_header "android/hardware_buffer_aidl.h";' \
    > aidl_stub/android/hardware/HardwareBuffer.aidl
  echo 'package android.view; @JavaOnlyStableParcelable @NdkOnlyStableParcelable parcelable Surface ndk_header "android/native_window_aidl.h";' \
    > aidl_stub/android/view/Surface.aidl
  C2=hi_c2/aidl_api/android.hardware.media.c2/2
  BP=hi_bp/aidl_api/android.hardware.media.bufferpool2/2
  FQ=hi_fmq/aidl_api/android.hardware.common.fmq/1
  HC=$GFX/hi_hcommon/aidl_api/android.hardware.common/2
  GC=$GFX/hi_common/aidl_api/android.hardware.graphics.common/7
  for d in "$C2:2" "$BP:2" "$FQ:1" "$HC:2" "$GC:7"; do
    dir=${d%:*}; ver=${d##*:}; hash=$(tail -1 "$dir/.hash")
    find "$dir" -name '*.aidl' | while read -r f; do
      "$GFX/bt/android-15/aidl" --lang=ndk --structured --stability=vintf --version="$ver" --hash="$hash" \
        -I$C2 -I$BP -I$FQ -I"$HC" -I"$GC" -I"$W/aidl_stub" -o gen/src -h gen/h "$f"
    done
  done
  touch gen/.done
fi

RES=$($CLANG -print-resource-dir)
A=$ROOT/apex/com.android.media.swcodec/lib64; S=$ROOT/system/lib64
$CLANG --target=aarch64-linux-android35 -std=gnu++20 -fPIC -O2 -fno-rtti -Wall -Wno-deprecated-declarations \
  -Wno-unused-function -Wno-invalid-specialization -nostdinc -nostdinc++ -D__ANDROID_APEX__ \
  -isystem "$GFX/cxx_aarch64/c++/v1" -isystem "$GFX/cxx" -isystem "$RES/include" -isystem "$GFX/bionic_inc" \
  -isystem "$GFX/bionic_uapi" -isystem "$GFX/bionic_uapi/asm-arm64" -isystem "$GFX/bionic_auapi" \
  -I"$W/gen/h" -I"$W/codec2/core/include" -I"$W/codec2/vndk/include" -I"$W/codec2/vndk/internal" -I"$W/codec2/components/base/include" \
  -I"$W/codec2/sfplugin/utils" -I"$W/codec2/hal/aidl/include" -I"$W/codec2/hal/common/include" \
  -I"$W/sf_foundation/include" -I"$W/av_include" -I"$W/bp2/aidl/default/include" -I"$W/libbase" \
  -I"$W/libutils/include" -I"$W/libutils/binder/include" -I"$W/libsystem_inc" -I"$W/libcutils_all/include" \
  -I"$W/libfmq_inc" -I"$W/nw" -I"$W/nbase" -I"$W/arect" -I"$W/hidl_base" -I"$W/hidl_transport" -I"$W/hwbinder_inc" -I"$W/media_plugin" -I"$W/libhardware_inc" -I"$GFX/liblog_inc" \
  -I"$GFX/binder_ndk/include_cpp" -I"$GFX/binder_ndk/include_ndk" -I"$GFX/binder_ndk/include_platform" \
  -fuse-ld=lld -nostdlib -Wl,--allow-shlib-undefined -Wl,-z,max-page-size=16384 \
  -Wl,--dynamic-linker=/system/bin/linker64 -pie "$CRT/crtbegin_dynamic.o" "$HERE/c2phone.cpp" "$CRT/crtend_android.o" \
  -o "$OUT/c2phone" -L"$ROOT/apex/com.android.runtime/lib64/bionic" -L"$A" -L"$S" \
  -lcodec2 -lcodec2_vndk -lcodec2_soft_common -lcodec2_aidl_V2 -lsfplugin_ccodec_utils -lstagefright_foundation \
  -l:android.hardware.media.c2-V2-ndk.so -lbase -lutils -lcutils -lbinder_ndk -llog -lc++ -lc -lm -ldl -Wl,-s
ls -la "$OUT/c2phone"
