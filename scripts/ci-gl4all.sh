#!/usr/bin/env bash
# CI: builds GL4ALL's Android libraries from external/gl4all (unless a cached package
# exists) and installs them into the app. Needs ANDROID_NDK, cmake, ninja, python3, zip.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
SRC=$ROOT/external/gl4all
DIST=${GL4ALL_DIST:-$ROOT/build/gl4all-dist}
[ -f "$SRC/tools/android/build-android-libs.sh" ] ||
    { echo "no GL4ALL source with tools/android in $SRC (0.1.11 or newer needed)" >&2; exit 1; }

if ! ls "$DIST"/gl4all-*-android.zip >/dev/null 2>&1; then
    OUT=$DIST BUILD_ROOT=$ROOT/build/gl4all-build ANDROID_API=26 \
        ABIS="arm64-v8a armeabi-v7a" bash "$SRC/tools/android/build-android-libs.sh"
else
    echo "using cached $(ls "$DIST"/gl4all-*-android.zip)"
fi
bash "$ROOT/scripts/install-gl4all.sh" "$(ls "$DIST"/gl4all-*-android.zip | head -1)"
