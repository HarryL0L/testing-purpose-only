#!/bin/sh
# Android 17's "System updates" page (an asset of the app, sysupdate.apk):
#   ./build.sh BUILD_TOOLS_DIR ANDROID_JAR KEYSTORE OUT_APK
set -e
here=$(cd "$(dirname "$0")" && pwd); tmp=$(mktemp -d)
"$1/aapt2" compile --dir "$here/res" -o "$tmp/res.zip"
"$1/aapt2" link -I "$2" --manifest "$here/AndroidManifest.xml" --min-sdk-version 34 --java "$tmp/gen" --target-sdk-version 34 \
    -o "$tmp/unsigned.apk" "$tmp/res.zip"
javac -source 8 -target 8 -Xlint:-options -cp "$2" -d "$tmp/classes" $(find "$here/src" "$tmp/gen" -name '*.java')
"$1/d8" --min-api 34 --lib "$2" --output "$tmp" $(find "$tmp/classes" -name '*.class')
(cd "$tmp" && zip -q unsigned.apk classes.dex)
"$1/zipalign" -f 4 "$tmp/unsigned.apk" "$tmp/aligned.apk"
"$1/apksigner" sign --ks "$3" --ks-pass pass:android --v4-signing-enabled false --out "$4" "$tmp/aligned.apk"
rm -rf "$tmp"
