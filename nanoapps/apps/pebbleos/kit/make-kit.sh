#!/bin/sh
# SPDX-License-Identifier: MIT
# Put the pebble-v3-3 kit together from this tree's build (./start pebbleos
# fetch, ./start sdk build pebbleos): the v3 app, its icon and its resource
# flash banks in the iPod's layout under OUT/iPod, the copy step, README,
# NOTICE and SHA256SUMS.txt. The resource banks hold fonts and images from
# PebbleOS's build (Agency FB-derived fonts, logos): the kit is for one
# person's own iPod and is never put in a public repository.
#
#   sh nanoapps/apps/pebbleos/kit/make-kit.sh OUT_DIR
set -eu
[ $# = 1 ] || { sed -n '3,10p' "$0"; exit 2; }
OUT=$1
HERE=$(cd "$(dirname "$0")" && pwd)
TREE=$(cd "$HERE/../../../.." && pwd)
A="$TREE/untether/artifacts/extra"
EXE="$A/Executables/PebbleOS.hbapp"; ICON="$A/Icons/PebbleOS.bin"; DATA="$A/Data/PebbleOS"
sha256() { if command -v sha256sum >/dev/null 2>&1; then sha256sum "$@"; else shasum -a 256 "$@"; fi; }
for f in "$EXE" "$ICON" "$DATA/flash/00.bin"; do [ -f "$f" ] || { echo "not built: $f (./start sdk build pebbleos)"; exit 1; }; done
# the app the catalog expects (host/app_catalog: PebbleOS sha256)
want=$(cd "$TREE" && python3 -c "import sys; sys.path.insert(0, '.'); from host.app_catalog import by_name; print(by_name()['PebbleOS']['sha256'])")
[ "$(sha256 "$EXE" | cut -d' ' -f1)" = "$want" ] || { echo "PebbleOS.hbapp is not the build the catalog lists ($want)"; exit 1; }
[ ! -e "$OUT" ] || { echo "$OUT exists; pick a new folder"; exit 1; }
mkdir -p "$OUT/iPod/Apps/Executables" "$OUT/iPod/Apps/Icons" "$OUT/iPod/Apps/Data/PebbleOS"
cp "$EXE" "$OUT/iPod/Apps/Executables/PebbleOS.hbapp"
cp "$ICON" "$OUT/iPod/Apps/Icons/PebbleOS.bin"
# the same app as a Home folder (Apps/PebbleOS.nanoapp), made the way
# ./start package pebbleos makes it (pack_nanoapp_simple: generated icon,
# manifest with the runtime ABI and the app's size and checksum), with the
# pinned screen DB; its app.hbapp must be the catalog's build too
ST=$(mktemp -d "${TMPDIR:-/tmp}/pebble-stage.XXXXXX")
(cd "$TREE" && python3 -c "
import sys; sys.path[:0] = ['.', 'nanoapps/tools']
from pathlib import Path
from host.deps import ensure_fontawesome
ensure_fontawesome()
import build_apps
build_apps.use_prebuilt_screens(build_apps.SCREEN, 'pebble-v3-3 kit')
from pack_nanoapp_simple import stage_one
stage_one('pebbleos', Path(sys.argv[1]))
" "$ST" >/dev/null) || { rm -rf "$ST"; echo "could not make the PebbleOS.nanoapp folder"; exit 1; }
[ "$(sha256 "$ST/Apps/PebbleOS.nanoapp/app.hbapp" | cut -d' ' -f1)" = "$want" ] || { rm -rf "$ST"; echo "the folder's app.hbapp is not the catalog's build"; exit 1; }
cp -R "$ST/Apps/PebbleOS.nanoapp" "$OUT/iPod/Apps/"
rm -rf "$ST"
cp -R "$DATA/flash" "$OUT/iPod/Apps/Data/PebbleOS/"
cp "$HERE/copy-pebble.sh" "$OUT/"
# watch faces and apps: the Mac step that fetches them (they are not in the kit)
mkdir -p "$OUT/mac"
cp "$HERE/get-pebble-apps.sh" "$HERE/pebble-apps.txt" "$HERE/../slim_pbw.py" "$OUT/mac/"
sed -n 's/^\([A-Za-z0-9]*\) [^ ]* [0-9a-f]\{64\} \([0-9a-f]\{64\}\).*$/\2  iPod\/Apps\/Data\/PebbleOS\/apps\/\1.pbw/p' \
	"$HERE/pebble-apps.txt" > "$OUT/apps-SHA256SUMS.txt"
cp "$HERE/README.txt" "$OUT/README.txt"
cp "$HERE/../NOTICE" "$OUT/NOTICE.txt"
mkdir -p "$OUT/LICENSES"
for f in LICENSE NOTICE; do
	[ -f "$TREE/build/pebbleos/$f" ] && cp "$TREE/build/pebbleos/$f" "$OUT/LICENSES/PebbleOS-$f.txt"
done
(cd "$OUT" && find . -type f ! -name SHA256SUMS.txt | sed 's|^\./||' | LC_ALL=C sort | while read -r f; do sha256 "$f"; done > SHA256SUMS.txt)
echo "made $OUT ($(du -sh "$OUT" | cut -f1))"
