#!/bin/sh
# The image's Gallery2.apk with this folder's main screen, viewer and editor. Its code
# goes first (classes.dex), so its GalleryActivity is the one used; the image's
# own code (trimming, wallpaper, widgets) follows as classes2.dex.
#   ./build.sh BUILD_TOOLS_DIR ANDROID_JAR KEYSTORE GALLERY2_APK OUT_APK
set -e
here=$(cd "$(dirname "$0")" && pwd); tmp=$(mktemp -d)
mkdir "$tmp/classes"
javac -parameters -source 8 -target 8 -Xlint:-options -Xlint:-deprecation -nowarn -cp "$2" -d "$tmp/classes" \
    $(find "$here/src" -name '*.java')
"$1/d8" --release --min-api 31 --lib "$2" --output "$tmp" $(find "$tmp/classes" -name '*.class')
PYTHONDONTWRITEBYTECODE=1 python3 - "$4" "$tmp/classes.dex" "$tmp/unsigned.apk" "$here" <<'P'
import sys, zipfile
src, dex, out, here = sys.argv[1:]
sys.path.insert(0, here)
import manifest
DAY_NIGHT = 0x010302e3  # @android:style/Theme.DeviceDefault.DayNight
with zipfile.ZipFile(src) as i, zipfile.ZipFile(out, 'w') as o:
    names = i.namelist()
    assert 'classes2.dex' not in names, 'not the image\'s own Gallery2.apk'
    o.writestr('classes.dex', open(dex, 'rb').read())
    for n in names:
        if n.startswith('META-INF/') and n.endswith(('.SF', '.RSA', '.MF')): continue
        d = i.read(n)
        if n == 'AndroidManifest.xml':
            d = manifest.edit(d, 'com.android.gallery3d.app.GalleryActivity', DAY_NIGHT)
        o.writestr('classes2.dex' if n == 'classes.dex' else n, d)
P
"$1/zipalign" -f -p 4 "$tmp/unsigned.apk" "$tmp/aligned.apk"
"$1/apksigner" sign --ks "$3" --ks-pass pass:android --v4-signing-enabled false --out "$5" "$tmp/aligned.apk"
rm -rf "$tmp"
