#!/bin/bash
# npolicy and libnpolicy.so, against an Android 17 image's libraries (as nkeys/build.sh):
#   build.sh OUT ROOT CRT
# Bionic's headers and libsepol (LGPL 2.1, unchanged, from Android's source): fetched, or
# NAUDIO_WORK of an earlier build.
set -euo pipefail
OUT=$(realpath -m "$1"); ROOT=$(realpath "$2"); CRT=$(realpath "$3")
HERE=$(cd "$(dirname "$0")" && pwd)
TAG=${TAG:-android-17.0.0_r1}
CLANG=${CLANG:-clang-20}
W=${NAUDIO_WORK:-$OUT/work}
mkdir -p "$OUT" "$W"
for p in "bionic_inc bionic libc/include" "bionic_uapi bionic libc/kernel/uapi" \
         "bionic_auapi bionic libc/kernel/android/uapi" "sepol external/selinux libsepol"; do
  set -- $p
  if [ ! -e "$W/$1/.done" ]; then
    rm -rf "${W:?}/$1" && mkdir -p "$W/$1"
    curl -sSfL --retry 3 "https://android.googlesource.com/platform/$2/+archive/refs/tags/$TAG/$3.tar.gz" |
      tar xz -C "$W/$1"
    touch "$W/$1/.done"
  fi
done
RES=$($CLANG -print-resource-dir)
F="--target=aarch64-linux-android35 -std=gnu17 -O2 -Wall -Werror -fstack-protector-strong -ffunction-sections
  -fdata-sections -nostdinc -isystem $RES/include -isystem $W/bionic_inc -isystem $W/bionic_uapi
  -isystem $W/bionic_uapi/asm-arm64 -isystem $W/bionic_auapi -fuse-ld=lld -nostdlib -Wl,-z,max-page-size=16384
  -Wl,--gc-sections -Wl,--no-undefined -L$ROOT/apex/com.android.runtime/lib64/bionic -L$ROOT/system/lib64
  -Wl,--allow-shlib-undefined -Wl,-s"
$CLANG $F -fPIE -pie -D_GNU_SOURCE -DHAVE_REALLOCARRAY -I"$W/sepol/include" -I"$W/sepol/src" \
  -Wl,-dynamic-linker,/system/bin/linker64 "$CRT/crtbegin_dynamic.o" "$HERE/npolicy.c" "$W"/sepol/src/*.c \
  "$CRT/crtend_android.o" -lc -o "$OUT/npolicy"
$CLANG $F -fPIC -fvisibility=hidden -shared -Wl,-soname,libnpolicy.so "$CRT/crtbegin_so.o" "$HERE/libnpolicy.c" \
  "$CRT/crtend_so.o" -llog -lc -ldl -o "$OUT/libnpolicy.so"
ls -la "$OUT/npolicy" "$OUT/libnpolicy.so"
