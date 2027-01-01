#!/bin/bash
# libnkeys.so, against an Android 17 image's libraries (as naudio/build.sh):
#   build.sh OUT ROOT CRT
# Bionic's headers: fetched, or NAUDIO_WORK of an earlier naudio build.
set -euo pipefail
OUT=$(realpath -m "$1"); ROOT=$(realpath "$2"); CRT=$(realpath "$3")
HERE=$(cd "$(dirname "$0")" && pwd)
TAG=${TAG:-android-17.0.0_r1}
CLANG=${CLANG:-clang-20}
W=${NAUDIO_WORK:-$OUT/work}
mkdir -p "$OUT" "$W"
for p in "bionic_inc libc/include" "bionic_uapi libc/kernel/uapi" \
         "bionic_auapi libc/kernel/android/uapi"; do
  set -- $p
  if [ ! -e "$W/$1/.done" ]; then
    rm -rf "${W:?}/$1" && mkdir -p "$W/$1"
    curl -sSfL --retry 3 \
      "https://android.googlesource.com/platform/bionic/+archive/refs/tags/$TAG/$2.tar.gz" |
      tar xz -C "$W/$1"
    touch "$W/$1/.done"
  fi
done
RES=$($CLANG -print-resource-dir)
$CLANG --target=aarch64-linux-android35 -std=gnu17 -fPIC -O2 -Wall -Werror -fstack-protector-strong \
  -fvisibility=hidden -nostdinc -isystem "$RES/include" -isystem "$W/bionic_inc" \
  -isystem "$W/bionic_uapi" -isystem "$W/bionic_uapi/asm-arm64" -isystem "$W/bionic_auapi" \
  -fuse-ld=lld -nostdlib -Wl,-z,max-page-size=16384 -shared -Wl,-soname,libnkeys.so -Wl,--no-undefined \
  "$CRT/crtbegin_so.o" "$HERE/nkeys.c" "$CRT/crtend_so.o" -o "$OUT/libnkeys.so" \
  -L"$ROOT/apex/com.android.runtime/lib64/bionic" -L"$ROOT/system/lib64" -lbinder_ndk -lcrypto -llog -lc -ldl \
  -Wl,--allow-shlib-undefined -Wl,-s
ls -la "$OUT/libnkeys.so"
