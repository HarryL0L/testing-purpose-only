#!/bin/sh
# Makes the built app the one that phones update to: prebuilt/android17.apk and
# prebuilt/update.properties (what Updater.java reads), to be pushed together.
# (Only parts of Android 17 changed: release-system.sh.)
#   tools/release.sh BUILD_TOOLS_DIR "What's new, one line"
set -e
cd "$(dirname "$0")/.."
apk=app/app/build/outputs/apk/debug/app-debug.apk
set -- "$1" "$2" $("$1/aapt2" dump badging $apk | sed -n "s/^package:.* versionCode='\([0-9]*\)' versionName='\([^']*\)'.*/\1 \2/p")
[ -n "$4" ] && [ -n "$2" ]
cp $apk prebuilt/android17.apk
rm -rf prebuilt/system  # all in the app now
{
    echo "versionCode=$3"
    echo "versionName=$4"
    echo "size=$(stat -c %s $apk)"
    echo "sha256=$(sha256sum $apk | cut -d' ' -f1)"
    printf 'notes=%s\n' "$2"
} > prebuilt/update.properties
cat prebuilt/update.properties
