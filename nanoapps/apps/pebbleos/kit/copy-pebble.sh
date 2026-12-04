#!/bin/sh
# SPDX-License-Identifier: MIT
# PebbleOS v3 for the NanoApps base (kit pebble-v3-3): plain file copies onto
# the iPod's disk in Disk Mode, nothing else. No firmware, no install.
#
#   sh copy-pebble.sh           replace the PebbleOS app on the iPod with v3
#                               and its resource files
#   sh copy-pebble.sh --check   only look: what is on the iPod now
#   sh copy-pebble.sh --undo    put back exactly what was there before
#
# PebbleOS must already be on the iPod's Home, either way it can be there:
# as the folder Apps/PebbleOS.nanoapp (app.hbapp, icon.bin, manifest.napp;
# how it was on the iPod tested on 3 Dec) or in the launcher's pack
# (Apps/Executables/PebbleOS.hbapp and Apps/Icons/PebbleOS.bin, from
# ./start nabase add PebbleOS). The kit carries v3 for both and replaces
# what is there (both, if both are); the launcher's app list is not
# changed. The resource files (Apps/Data/PebbleOS) are replaced either way.
# Watch faces and apps: if sh mac/get-pebble-apps.sh made them in this
# folder, they are copied too (Apps/Data/PebbleOS/apps; PebbleOS installs
# them when it starts); apps-SHA256SUMS.txt has their check numbers.
# Run it from your
# nano7kit folder (cd ~/nano7/nano7kit-nabase) right after
# ./start nabase backup. Before it changes anything it checks:
# - a nano7kit backup finished in the last 2 hours, and the iPod is mounted
#   where that backup found it;
# - every file to copy matches its check number (SHA256SUMS.txt here);
# - there is room on the iPod.
# Every file it replaces is first saved to
# ~/nano7-tests/ipod-originals/pebble-v3-3/<time>/ and checked; every file it
# copies is read back and checked.
#
# Settings for tests only: IPOD_VOLUME, IPOD_ORIGINALS, NABASE_BACKUPS,
# IPOD_TEST_DIR=1 (accept a plain folder as the iPod), IPOD_FREE_KB.
set -u

NAME=pebble-v3-3
TAG=PEBBLEV33
KIT=$(cd "$(dirname "$0")" && pwd)
SUMS="$KIT/SHA256SUMS.txt"
ORIG=${IPOD_ORIGINALS:-$HOME/nano7-tests/ipod-originals}
SAVE_TOP=$ORIG/$NAME
RECORD="$SAVE_TOP/last-copy.txt"
MAX_AGE_MIN=120
SPARE_MB=10
STALE=

die() {
	echo "STOPPED: $*"
	echo "Nothing more was changed. Send this Terminal text."
	exit 1
}

sha() {
	if command -v shasum >/dev/null 2>&1; then
		shasum -a 256 "$1" | cut -d' ' -f1
	else
		sha256sum "$1" | cut -d' ' -f1
	fi
}

size() { wc -c < "$1" | tr -d ' '; }

# copy without macOS extra data (no ._ files on the iPod)
CPX=
t=$(mktemp "${TMPDIR:-/tmp}/pebble.XXXXXX") || die "no temporary file"
if cp -X "$SUMS" "$t" 2>/dev/null; then CPX=-X; fi
rm -f "$t"

copy_checked() { # SRC DEST SHA
	mkdir -p "$(dirname "$2")" || return 1
	rm -f "$2.part"
	cp $CPX "$1" "$2.part" || { rm -f "$2.part"; return 1; }
	mv -f "$2.part" "$2" || return 1
	[ "$(sha "$2")" = "$3" ]
}

MODE=copy
case "${1:-}" in
"") ;;
--check) MODE=check ;;
--undo) MODE=undo ;;
*) sed -n '6,11p' "$0"; exit 2 ;;
esac

[ -f "$SUMS" ] || die "SHA256SUMS.txt is not next to this script"
LIST=$(sed -n 's/^\([0-9a-f]\{64\}\)  iPod\/\(.*\)$/\1 \2/p' "$SUMS")
[ -n "$LIST" ] || die "SHA256SUMS.txt lists no iPod files"
# the watch faces and apps that mac/get-pebble-apps.sh made here, if any
APPSUMS="$KIT/apps-SHA256SUMS.txt"
A=
if [ -f "$APPSUMS" ]; then
	A=$(sed -n 's/^\([0-9a-f]\{64\}\)  iPod\/\(.*\)$/\1 \2/p' "$APPSUMS" | while read -r h p; do
		[ -f "$KIT/iPod/$p" ] && echo "$h $p"; done)
	[ -n "$A" ] && LIST=$(printf '%s\n%s\n' "$LIST" "$A")
fi
hash_in() { echo "$LIST" | awk -v p="$1" '{ h = $1; $1 = ""; sub(/^ /, ""); if ($0 == p) print h }'; }

# ---- the backup gate ------------------------------------------------------
BDIR=
for d in "${NABASE_BACKUPS:-}" "$PWD/build/nanoapps-base-backups" \
	"$HOME/nano7/nano7kit-nabase/build/nanoapps-base-backups"; do
	if [ -n "$d" ] && [ -d "$d" ]; then BDIR=$d; break; fi
done
[ -n "$BDIR" ] || die "no nano7kit backups found. Run the backup first (cd ~/nano7/nano7kit-nabase, ./start nabase backup)."
LAST=$(find "$BDIR" -mindepth 2 -maxdepth 2 -name backup.json -mmin -$MAX_AGE_MIN 2>/dev/null | sort | tail -n 1)
if [ "$MODE" != check ] && [ -z "$LAST" ]; then
	die "no backup from the last 2 hours in $BDIR. Run ./start nabase backup first and check it ends with NABASE_BACKUP_OK."
fi
[ -n "$LAST" ] || LAST=$(find "$BDIR" -mindepth 2 -maxdepth 2 -name backup.json 2>/dev/null | sort | tail -n 1)
BVOL=
[ -n "$LAST" ] && BVOL=$(sed -n 's/^ *"volume": *"\([^"]*\)".*$/\1/p' "$LAST" | head -n 1)
VOL=${IPOD_VOLUME:-${BVOL:-/Volumes/IPOD}}
[ -z "$BVOL" ] || [ "$VOL" = "$BVOL" ] || die "the iPod is at $VOL but the backup was made from $BVOL"
[ -d "$VOL/iOS" ] && [ -d "$VOL/Apps" ] || die "no iPod at $VOL (no iOS and Apps folders). Put it in Disk Mode and wait for Finder to show it."
if [ "${IPOD_TEST_DIR:-0}" != 1 ]; then
	mp=$(df -P "$VOL" | awk 'NR == 2 { for (i = 1; i <= 5; i++) $i = ""; sub(/^ +/, ""); print }')
	[ "$mp" = "$VOL" ] || die "$VOL is not a mounted disk"
fi
echo "iPod:    $VOL"
[ -n "$LAST" ] && echo "Backup:  $(dirname "$LAST")"

# ---- where PebbleOS is on this iPod ---------------------------------------
FOLDER=Apps/PebbleOS.nanoapp
HAS_FOLDER=; [ -f "$VOL/$FOLDER/manifest.napp" ] && HAS_FOLDER=1
HAS_PACK=; [ -f "$VOL/Apps/Executables/PebbleOS.hbapp" ] && HAS_PACK=1
# the kit's files this iPod gets: the resource files always, the app where
# it is now
used() { # REL: 0 if this iPod gets it
	case "$1" in
	"$FOLDER"/*) [ -n "$HAS_FOLDER" ] ;;
	Apps/Executables/* | Apps/Icons/*) [ -n "$HAS_PACK" ] ;;
	*) true ;;
	esac
}
SEL=$(echo "$LIST" | while read -r h p; do used "$p" && echo "$h $p"; done)

# ---- check ----------------------------------------------------------------
if [ "$MODE" = check ]; then
	echo "$LIST" | while read -r h p; do
		if ! used "$p"; then st="(not used: PebbleOS is not there)"
		elif [ ! -f "$VOL/$p" ]; then st="not on the iPod"
		elif [ "$(sha "$VOL/$p")" = "$h" ]; then st="same as this kit"
		else st="different (not this kit's)"; fi
		printf '  %-34s %s\n' "$p" "$st"
	done
	[ -n "$HAS_FOLDER" ] && echo "  PebbleOS is on the iPod's Home as $FOLDER (this kit replaces its three files)"
	[ -n "$HAS_PACK" ] && echo "  PebbleOS is in the launcher's pack (Apps/Executables): this kit replaces it"
	[ -n "$HAS_FOLDER$HAS_PACK" ] || echo "  PebbleOS is not on the iPod (no $FOLDER, no Apps/Executables/PebbleOS.hbapp): this kit only replaces it"
	[ -f "$RECORD" ] && echo "Last copy: $(sed -n 's/^made //p' "$RECORD") (sh copy-pebble.sh --undo puts back what was there)"
	echo "${TAG}_CHECK_DONE (nothing was changed)"
	exit 0
fi

# ---- undo -----------------------------------------------------------------
if [ "$MODE" = undo ]; then
	[ -f "$RECORD" ] || die "no $RECORD: nothing was copied from this Mac, so there is nothing to undo"
	[ "$(sed -n 's/^ipod //p' "$RECORD")" = "$VOL" ] || die "the last copy went to another iPod place than $VOL"
	SAVE=$(sed -n 's/^saved-in //p' "$RECORD")
	[ -d "$SAVE" ] || die "the saved originals ($SAVE) are gone; use the nabase backup instead"
	bad=0
	while read -r tag a b; do
		case "$tag" in
		saved)	# saved SHA REL: put the original back
			[ -f "$SAVE/$b" ] && [ "$(sha "$SAVE/$b")" = "$a" ] || { echo "  $b: the saved copy is damaged"; bad=1; continue; }
			copy_checked "$SAVE/$b" "$VOL/$b" "$a" || { echo "  $b: could not put it back"; bad=1; continue; }
			echo "  $b: put back" ;;
		new)	# new REL: was not there before
			rm -f "$VOL/$a" && echo "  $a: taken away (was not there before)" ;;
		esac
	done < "$RECORD"
	[ $bad = 0 ] || die "some files could not be put back (above); the saved copies are in $SAVE"
	mv -f "$RECORD" "$RECORD.undone-$(date +%Y%m%d-%H%M%S)"
	sync
	echo "${TAG}_UNDO_OK (the saved copies stay in $SAVE)"
	exit 0
fi

# ---- copy -----------------------------------------------------------------
[ -n "$HAS_FOLDER$HAS_PACK" ] || die "PebbleOS is not on this iPod's Home (no $FOLDER, no Apps/Executables/PebbleOS.hbapp). This kit only replaces it with v3."
echo "Checking this kit's files..."
echo "$LIST" | while read -r h p; do
	[ -f "$KIT/iPod/$p" ] || { echo "missing iPod/$p"; exit 1; }
	[ "$(sha "$KIT/iPod/$p")" = "$h" ] || { echo "damaged iPod/$p"; exit 1; }
done || die "this kit's folder is incomplete or damaged (above); copy the kit to this Mac again"

need=0
for p in $(echo "$SEL" | awk '{ print $2 }'); do need=$((need + $(size "$KIT/iPod/$p"))); done
need_kb=$((need / 1024 + SPARE_MB * 1024))
free_kb=${IPOD_FREE_KB:-$(df -Pk "$VOL" | awk 'NR == 2 { print $4 }')}
[ "$free_kb" -ge "$need_kb" ] || die "not enough room on the iPod: $free_kb KB free, $need_kb KB needed"

[ ! -f "$RECORD" ] || die "this kit was already copied ($(sed -n 's/^made //p' "$RECORD")). Run sh copy-pebble.sh --undo first, then copy again."
STAMP=$(date +%Y%m%d-%H%M%S)
SAVE="$SAVE_TOP/$STAMP"
mkdir -p "$SAVE" || die "could not make $SAVE"
{
	echo "made $STAMP"
	echo "ipod $VOL"
	echo "backup $(dirname "$LAST")"
	echo "saved-in $SAVE"
} > "$RECORD.new" || die "could not write $RECORD"

echo "Saving what is on the iPod now..."
for p in $(echo "$SEL" | awk '{ print $2 }') $STALE; do
	if [ -f "$VOL/$p" ]; then
		h=$(sha "$VOL/$p")
		copy_checked "$VOL/$p" "$SAVE/$p" "$h" || die "could not save $p to $SAVE"
		echo "saved $h $p" >> "$RECORD.new"
	else
		echo "new $p" >> "$RECORD.new"
	fi
done
mv -f "$RECORD.new" "$RECORD" || die "could not write $RECORD"

echo "Copying..."
echo "$SEL" | while read -r h p; do
	copy_checked "$KIT/iPod/$p" "$VOL/$p" "$h" || { echo "  $p: copy did not read back right"; exit 1; }
	echo "  $p"
done || die "a copy failed (above). sh copy-pebble.sh --undo puts back what was there"
for p in $STALE; do
	if [ -f "$VOL/$p" ]; then
		rm -f "$VOL/$p" && echo "  $p: taken away (saved)"
	fi
done
sync
echo "Done. Eject the iPod (diskutil eject \"$VOL\"), then on its Home Screen:"
echo "  PebbleOS: tap it. v3 adds Stopwatch, Timer, Music (the iPod's player) and battery."
[ -n "${A:-}" ] && echo "  The watch faces and apps install while PebbleOS starts (the launcher lists them)."
echo "${TAG}_COPY_OK"
