#!/usr/bin/env bash
# Installs a GL4ALL Android package (gl4all-<version>-android.zip, made by GL4ALL's
# tools/android/build-android-libs.sh) into the app:
#   jniLibs/<abi>/libgl4all.so -> app/src/main/jniLibs/<abi>/
#   licenses/                  -> app/src/main/assets/licenses/gl4all/
# and checks the header matches the copy the app compiles against.
# Usage: scripts/install-gl4all.sh path/to/gl4all-<version>-android.zip
set -euo pipefail

ZIP=$(realpath "${1:?usage: $0 gl4all-<version>-android.zip}")
ROOT=$(cd "$(dirname "$0")/.." && pwd)
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
unzip -q "$ZIP" -d "$TMP"
PKG=$(find "$TMP" -mindepth 1 -maxdepth 1 -type d | head -1)
[ -d "$PKG/jniLibs" ] || { echo "not a GL4ALL Android package: $ZIP" >&2; exit 1; }

for dir in "$PKG"/jniLibs/*/; do
    abi=$(basename "$dir")
    mkdir -p "$ROOT/app/src/main/jniLibs/$abi"
    cp "$dir/libgl4all.so" "$ROOT/app/src/main/jniLibs/$abi/"
    echo "installed $abi/libgl4all.so ($(wc -c < "$dir/libgl4all.so") bytes)"
done

rm -rf "$ROOT/app/src/main/assets/licenses/gl4all"
mkdir -p "$ROOT/app/src/main/assets/licenses/gl4all"
cp -r "$PKG/licenses/." "$ROOT/app/src/main/assets/licenses/gl4all/"

HDR=$ROOT/app/src/main/cpp/third_party/gl4all/include/GL4ALL/gl4all.h
if ! cmp -s "$PKG/include/GL4ALL/gl4all.h" "$HDR"; then
    cp "$PKG/include/GL4ALL/gl4all.h" "$HDR"
    echo "note: gl4all.h changed; check app/src/main/cpp/gl4all_loader.c still matches" >&2
fi
cat "$PKG/BUILD-INFO.txt" 2>/dev/null || true
