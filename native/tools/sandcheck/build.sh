#!/bin/bash
# sandcheck, for Android 9 and later: build.sh OUT ROOT CRT (as nkeys/build.sh; bionic's
# headers from NAUDIO_WORK)
set -euo pipefail
OUT=$(realpath -m "$1"); ROOT=$(realpath "$2"); CRT=$(realpath "$3"); W=$NAUDIO_WORK
HERE=$(cd "$(dirname "$0")" && pwd)
CLANG=${CLANG:-clang-20}
RES=$($CLANG -print-resource-dir)
$CLANG --target=aarch64-linux-android28 -std=gnu17 -fPIE -O2 -Wall -Werror -nostdinc \
  -isystem "$RES/include" -isystem "$W/bionic_inc" -isystem "$W/bionic_uapi" \
  -isystem "$W/bionic_uapi/asm-arm64" -isystem "$W/bionic_auapi" \
  -fuse-ld=lld -nostdlib -pie -Wl,-z,max-page-size=16384 -Wl,-dynamic-linker,/system/bin/linker64 \
  "$CRT/crtbegin_dynamic.o" "$HERE/sandcheck.c" "$CRT/crtend_android.o" -o "$OUT" \
  -L"$ROOT/apex/com.android.runtime/lib64/bionic" -lc -Wl,--allow-shlib-undefined -Wl,-s
ls -la "$OUT"
