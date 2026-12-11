#!/bin/sh
# Builds the offline Termux reference data the app's code tools use (engine/TermuxData.kt):
#   recipes.zip     every package recipe (build.sh) and subpackage file from termux-packages
#   docs/*.md       packaging guides: the termux-packages wiki + key pages of the Termux wiki
#   packages.txt    every package and subpackage name (for dependency checks)
#   variables.txt   every TERMUX_PKG_* variable used in recipes (catches invented ones)
#   steps.txt       every termux_step_* function recipes define
#   licenses.txt    every license name used in recipes
#   functions.txt   every termux_* function the build system defines (scripts/build: steps, termux_setup_*, …)
#   recipes.zip also holds scripts/build (the default build steps), scripts/properties.sh and
#   scripts/lint-packages.sh, so the model can read what the build system does by default
#   SOURCES.txt     where it all came from (commits / dates)
# TERMUX_PACKAGES_REF=<commit> pins termux-packages to a commit (default: the latest).
# Output: app/src/main/assets/termux/ (committed; re-run to refresh).
# Needs: git, curl, zip, grep, sed, sort.
#
# Licensing: each recipe is under the license of the package it builds; the scripts/ files are
# Apache-2.0 (termux-packages' LICENSE.md, copied along);
# the wiki pages are under their sites' licenses. Kept as reference material, unchanged.
set -eu
cd "$(dirname "$0")/../.."
OUT=app/src/main/assets/termux
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT

git clone -q --filter=blob:none --sparse https://github.com/termux/termux-packages.git "$WORK/tp"
[ -n "${TERMUX_PACKAGES_REF:-}" ] && (cd "$WORK/tp" && git checkout -q "$TERMUX_PACKAGES_REF")
(cd "$WORK/tp" && git sparse-checkout set --no-cone \
    '/scripts/build/' '/scripts/updates/' '/scripts/properties.sh' '/scripts/lint-packages.sh' \
    '/packages/*/build.sh' '/packages/*/*.subpackage.sh' \
    '/x11-packages/*/build.sh' '/x11-packages/*/*.subpackage.sh' \
    '/root-packages/*/build.sh' '/root-packages/*/*.subpackage.sh' '/LICENSE.md')
git clone -q --depth 1 https://github.com/termux/termux-packages.wiki.git "$WORK/wiki"

rm -rf "$OUT" && mkdir -p "$OUT/docs"
(cd "$WORK/tp" && { find packages x11-packages root-packages \( -name build.sh -o -name '*.subpackage.sh' \)
                    find scripts/build -name '*.sh'; echo scripts/properties.sh; echo scripts/lint-packages.sh; } \
    | sort | zip -q -9 -X -@ "$OLDPWD/$OUT/recipes.zip")
(cd "$WORK/tp" && grep -rhoE '^termux_[a-z0-9_]+[[:space:]]*\(\)' scripts/build scripts/updates | sed 's/[[:space:]]*()//' | sort -u) > "$OUT/functions.txt"

# package names: folder names + subpackage file names
(cd "$WORK/tp" && { find packages x11-packages root-packages -name build.sh | sed 's#^[^/]*/\([^/]*\)/build.sh$#\1#'
                    find packages x11-packages root-packages -name '*.subpackage.sh' | sed 's#.*/\([^/]*\)\.subpackage\.sh$#\1#'; } | sort -u) > "$OUT/packages.txt"
(cd "$WORK/tp" && grep -rhoE '^[[:space:]]*TERMUX_PKG_[A-Z0-9_]+[+]?=' packages x11-packages root-packages | sed 's/[[:space:]]//g; s/[+]*=$//' | sort -u) > "$OUT/variables.txt"
(cd "$WORK/tp" && grep -rhoE '^termux_step_[a-z0-9_]+[[:space:]]*\(\)' packages x11-packages root-packages | sed 's/[[:space:]]*()//' | sort -u) > "$OUT/steps.txt"
# the value only: inside "…" or '…' (a # comment may follow), else up to the first space
(cd "$WORK/tp" && grep -rhE '^TERMUX_PKG_LICENSE=' packages x11-packages root-packages \
    | sed -E 's/^TERMUX_PKG_LICENSE=//; s/^"([^"]*)".*/\1/; '"s/^'([^']*)'.*/\\1/"'; s/[[:space:]]+#.*$//' \
    | tr ',' '\n' | sed 's/^ *//; s/ *$//' | grep -v '^$' | sort -u) > "$OUT/licenses.txt"

# docs: the packaging guides (termux-packages wiki) and the Termux wiki's developer pages
for p in Creating-new-package Building-packages Build-environment Coding-guideline Common-porting-problems \
         Termux-file-system-layout Termux-execution-environment Auto-updating-packages For-maintainers Package-Management; do
    cp "$WORK/wiki/$p.md" "$OUT/docs/$p.md"
done
for p in Differences_from_Linux Building_packages Development_Environments Package_Management; do
    curl -fsSL "https://wiki.termux.dev/wiki/$p?action=raw" > "$OUT/docs/wiki-$p.md"
done

{
    echo "termux-packages $(cd "$WORK/tp" && git log -1 --format='%H %cd' --date=short)"
    echo "termux-packages.wiki $(cd "$WORK/wiki" && git log -1 --format='%H %cd' --date=short)"
    echo "wiki.termux.dev pages fetched $(date -u +%Y-%m-%d)"
    echo "recipes: $(grep -c . "$OUT/packages.txt") package names"
} > "$OUT/SOURCES.txt"
# each recipe has the license of the package it builds (see this file)
cp "$WORK/tp/LICENSE.md" "$OUT/LICENSE-termux-packages.md"
cat "$OUT/SOURCES.txt"
du -sh "$OUT"
