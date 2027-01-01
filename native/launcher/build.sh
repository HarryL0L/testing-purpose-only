#!/bin/sh
# launchertap.dex: Launcher3's WorkspaceTouchListener (the image's own, disassembled)
# with onDoubleTap added. patches.txt puts it in front of the dex with the original.
#   ./build.sh BUILD_TOOLS_DIR ANDROID_JAR SMALI_CLASSPATH OUT.dex
set -e
here=$(cd "$(dirname "$0")" && pwd); tmp=$(mktemp -d)
mkdir "$tmp/c" "$tmp/d"
javac -source 8 -target 8 -Xlint:-options -nowarn -cp "$2" -d "$tmp/c" "$here/src/a17/LockPhone.java"
java -cp "$3" com.android.tools.smali.smali.Main a --api 34 -o "$tmp/tap.dex" "$here/WorkspaceTouchListener.smali"
"$1/d8" --release --min-api 34 --lib "$2" --output "$tmp/d" "$tmp/tap.dex" $(find "$tmp/c" -name '*.class')
cp "$tmp/d/classes.dex" "$4"
rm -rf "$tmp"
