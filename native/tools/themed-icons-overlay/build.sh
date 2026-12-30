#!/bin/sh
# A static overlay for the image: this one makes ThemePicker offer themed
# (Material You) icons; DIR builds another (../camera-icon-overlay):
#   ./build.sh BUILD_TOOLS_DIR ANDROID_JAR KEYSTORE OUT_APK [DIR]
set -e
here=$(cd "${5:-$(dirname "$0")}" && pwd); tmp=$(mktemp -d)
"$1/aapt2" compile --dir "$here/res" -o "$tmp/res.zip"
"$1/aapt2" link -I "$2" --manifest "$here/AndroidManifest.xml" --min-sdk-version 29 --target-sdk-version 37 \
    --no-compress -o "$tmp/unsigned.apk" "$tmp/res.zip"
"$1/zipalign" -f 4 "$tmp/unsigned.apk" "$tmp/aligned.apk"
"$1/apksigner" sign --ks "$3" --ks-pass pass:android --v4-signing-enabled false --out "$4" "$tmp/aligned.apk"
rm -rf "$tmp"
