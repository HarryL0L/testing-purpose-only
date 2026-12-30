#!/bin/sh
# Builds the keyboard fork (needs ANDROID_HOME, gradle, git, python3):
#   ./build.sh OUT_APK
# AOSP LatinIME at a fixed commit + latinime.patch + theme.py's look.
set -e
out=$(realpath -m "$1"); cd "$(dirname "$0")"
commit=127336e
if [ ! -d LatinIME ]; then
    git clone -q https://android.googlesource.com/platform/packages/inputmethods/LatinIME LatinIME
    git -C LatinIME checkout -q $commit
    git -C LatinIME apply ../latinime.patch
fi
rm -rf theme-res
python3 theme.py LatinIME/java/res theme-res
gradle -q assembleRelease
cp build/outputs/apk/release/*-release.apk "$out"
