#!/bin/sh
# Publishes parts of Android 17 that are newer than those in the published app,
# without a new version of it (SystemUpdate.java): every file of the app's assets
# that RuntimeService.installUpdates installs and that differs from the one in
# prebuilt/android17.apk goes to prebuilt/system, and into update.properties.
# For changes in the app's own code (or a new part) use release.sh. Push
# prebuilt/ whole.
#   tools/release-system.sh "What's new, one line"
set -e
cd "$(dirname "$0")/.."
[ -n "$1" ]
PYTHONDONTWRITEBYTECODE=1 python3 - "$1" <<'P'
import gzip, hashlib, os, re, sys, zipfile
A, OUT, PROPS = 'app/app/src/main/assets/', 'prebuilt/system/', 'prebuilt/update.properties'
java = open('app/app/src/main/java/io/github/harryl0l/a17/RuntimeService.java').read()
names = dict(re.findall(r'(\w+) = "(\w+\.bin)"', java))
table = java[java.index('String[][] files = {'):]
table = table[:table.index('\n        };')]
parts = [names.get(n, n.strip('"')) for n in re.findall(r'^\s*\{("[^"]+"|\w+), ', table, re.M)]
assert 'gallery.bin' in parts and 'napexd.jar' in parts
apk = zipfile.ZipFile('prebuilt/android17.apk')
old = [l for l in open(PROPS).read().splitlines() if l]
last = next((int(l.split('=')[1]) for l in old if l.startswith('system.version=')), 0)
lines = [l for l in old if not l.startswith('system.')]
lines += ['system.version=%d' % (last + 1), 'system.notes=' + sys.argv[1].replace('\\', '\\\\')]
os.makedirs(OUT, exist_ok=True)
keep = set()
for n in parts:
    d = open(A + n, 'rb').read()
    if d == apk.read('assets/' + n): continue
    z = gzip.compress(d, 9, mtime=0)
    open(OUT + n + '.gz', 'wb').write(z)
    keep.add(n + '.gz')
    lines.append('system.file.%s=%d %d %s' % (n, len(d), len(z), hashlib.sha256(d).hexdigest()))
if not keep: sys.exit('nothing differs from the published app')
for f in os.listdir(OUT):
    if f not in keep: os.remove(OUT + f)
open(PROPS, 'w').write('\n'.join(lines) + '\n')
P
cat prebuilt/update.properties
