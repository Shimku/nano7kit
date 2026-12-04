#!/bin/sh
# SPDX-License-Identifier: MIT
# Watch faces and apps for PebbleOS on the nano, on this Mac only (the iPod
# is not touched): downloads each one in pebble-apps.txt from Rebble's app
# store archive, checks it by its SHA-256, keeps only the part the nano uses
# (slim_pbw.py --stored: the same bytes on every Mac) and checks that too.
# The results go into iPod/Apps/Data/PebbleOS/apps/ in this kit's folder;
# copy-pebble.sh then copies them with the rest (they are listed in
# apps-SHA256SUMS.txt). Without this step the kit copies no apps.
#
#   sh mac/get-pebble-apps.sh
#
# Needs curl and python3 (3.9 or later). Downloads go to dl/ in this folder
# and are used again next time.
set -u
HERE=$(cd "$(dirname "$0")" && pwd)
KIT=$(dirname "$HERE")
DL="$KIT/dl"
OUT="$KIT/iPod/Apps/Data/PebbleOS/apps"
die() { echo "STOPPED: $*"; exit 1; }
sha() { if command -v shasum >/dev/null 2>&1; then shasum -a 256 "$1" | cut -d' ' -f1; else sha256sum "$1" | cut -d' ' -f1; fi; }
command -v curl >/dev/null 2>&1 || die "curl not found"
command -v python3 >/dev/null 2>&1 || die "python3 not found"
mkdir -p "$DL" "$OUT" || die "cannot make $DL or $OUT"
n=0
while read -r name url want slim rest; do
	case "$name" in "" | \#*) continue ;; esac
	f="$DL/$name.pbw"
	if [ ! -f "$f" ] || [ "$(sha "$f")" != "$want" ]; then
		rm -f "$f.part"
		curl -fsSL --retry 3 -o "$f.part" "$url" || die "$name: download failed ($url)"
		mv -f "$f.part" "$f" || die "$name: could not save the download"
	fi
	[ "$(sha "$f")" = "$want" ] || die "$name: the download is not the file this kit was made with"
	python3 "$HERE/slim_pbw.py" --stored "$f" "$OUT/$name.pbw.part" >/dev/null || die "$name: could not slim it"
	mv -f "$OUT/$name.pbw.part" "$OUT/$name.pbw" || die "$name: could not save it"
	[ "$(sha "$OUT/$name.pbw")" = "$slim" ] || die "$name: the slimmed file differs from the tested one"
	echo "  $name ($(wc -c < "$OUT/$name.pbw" | tr -d ' ') bytes)"
	n=$((n + 1))
done < "$HERE/pebble-apps.txt"
echo "$n watch faces and apps ready in iPod/Apps/Data/PebbleOS/apps"
echo "PEBBLE_APPS_OK: next, sh $KIT/copy-pebble.sh --check"
