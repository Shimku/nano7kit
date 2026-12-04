#!/bin/sh
# SPDX-License-Identifier: MIT
# Host test of copy-pebble.sh on a plain folder standing in for the iPod (no
# iPod): PebbleOS as a Home folder (Apps/PebbleOS.nanoapp), in the launcher's
# pack (Apps/Executables), both, and neither; --check changes nothing; copy,
# a second copy refused, --undo back to exactly what was there; the backup
# gate; a damaged kit file; watch faces and apps (copied, undone, a
# damaged one refused). Runs the script with each shell it finds: sh,
# dash, bash --posix.
#
#   sh nanoapps/apps/pebbleos/kit/test-copy-pebble.sh KIT_DIR
# (KIT_DIR made by make-kit.sh)
set -u
[ $# = 1 ] || { sed -n '3,11p' "$0"; exit 2; }
KIT=$(cd "$1" && pwd)
[ -f "$KIT/copy-pebble.sh" ] && [ -f "$KIT/SHA256SUMS.txt" ] || { echo "not a pebble-v3-3 kit: $KIT"; exit 2; }
T=$(mktemp -d "${TMPDIR:-/tmp}/pebble-test.XXXXXX")
trap 'rm -rf "$T"' EXIT
pass=0 fail=0
ok() { # STATUS TEXT
	if [ "$1" = 0 ]; then pass=$((pass + 1)); else fail=$((fail + 1)); echo "  FAIL $2"; fi
}
sha() { if command -v shasum >/dev/null 2>&1; then shasum -a 256 "$1" | cut -d' ' -f1; else sha256sum "$1" | cut -d' ' -f1; fi; }
tree_sums() { (cd "$1" && find . -type f | LC_ALL=C sort | while read -r f; do echo "$(sha "$f") $f"; done); }
kit_sha() { sed -n "s|^\([0-9a-f]\{64\}\)  iPod/$1\$|\1|p" "$KIT/SHA256SUMS.txt"; }

# a fake iPod: iOS/ and Apps/ (what the script looks for), old PebbleOS files
# in the given layout, old resource banks; a fresh backup record for it
fake_ipod() { # DIR LAYOUT(folder|pack|both|none)
	rm -rf "$1"; mkdir -p "$1/iOS" "$1/Apps/Data/PebbleOS/flash"
	echo old-bank > "$1/Apps/Data/PebbleOS/flash/00.bin"
	case "$2" in folder | both)
		mkdir -p "$1/Apps/PebbleOS.nanoapp"
		echo old-app > "$1/Apps/PebbleOS.nanoapp/app.hbapp"
		echo old-icon > "$1/Apps/PebbleOS.nanoapp/icon.bin"
		echo old-manifest > "$1/Apps/PebbleOS.nanoapp/manifest.napp" ;;
	esac
	case "$2" in pack | both)
		mkdir -p "$1/Apps/Executables" "$1/Apps/Icons"
		echo old-pack-app > "$1/Apps/Executables/PebbleOS.hbapp"
		echo old-pack-icon > "$1/Apps/Icons/PebbleOS.bin" ;;
	esac
	echo keep > "$1/Apps/AllApps-B.pack"
}
fresh_backup() { # IPOD_DIR
	rm -rf "$T/backups"; mkdir -p "$T/backups/20261203-150021"
	printf '{\n  "volume": "%s"\n}\n' "$1" > "$T/backups/20261203-150021/backup.json"
}

run() { # SHELL IPOD ARGS...: the copy script with test settings
	sh_cmd=$1; ipod=$2; shift 2
	IPOD_VOLUME=$ipod IPOD_ORIGINALS=$T/orig NABASE_BACKUPS=$T/backups IPOD_TEST_DIR=1 IPOD_FREE_KB=999999 \
		$sh_cmd "$KIT/copy-pebble.sh" "$@" 2>&1
}

shells="sh"
command -v dash >/dev/null 2>&1 && shells="$shells dash"
command -v bash >/dev/null 2>&1 && shells="$shells bash_posix"
bash_posix() { bash --posix "$@"; }

for s in $shells; do
	sh_cmd=$s
	[ "$s" = bash_posix ] && sh_cmd="bash --posix"

	for layout in folder pack both; do
		I=$T/ipod-$layout; rm -rf "$T/orig"
		fake_ipod "$I" $layout; fresh_backup "$I"
		before=$(tree_sums "$I")

		out=$(run "$sh_cmd" "$I" --check); r=$?
		echo "$out" | grep -q PEBBLEV33_CHECK_DONE; ok $((r + $?)) "$s $layout: --check runs"
		[ "$(tree_sums "$I")" = "$before" ]; ok $? "$s $layout: --check changes nothing"
		case $layout in
		folder) echo "$out" | grep -q 'as Apps/PebbleOS.nanoapp'; ok $? "$s folder: --check names the folder" ;;
		pack) echo "$out" | grep -q "launcher's pack"; ok $? "$s pack: --check names the pack" ;;
		esac

		out=$(run "$sh_cmd" "$I"); r=$?
		echo "$out" | grep -q PEBBLEV33_COPY_OK; ok $((r + $?)) "$s $layout: copy ends with PEBBLEV33_COPY_OK"
		[ "$(sha "$I/Apps/Data/PebbleOS/flash/00.bin")" = "$(kit_sha Apps/Data/PebbleOS/flash/00.bin)" ]
		ok $? "$s $layout: the resource banks are the kit's"
		if [ $layout != pack ]; then
			for f in app.hbapp icon.bin manifest.napp; do
				[ "$(sha "$I/Apps/PebbleOS.nanoapp/$f")" = "$(kit_sha "Apps/PebbleOS.nanoapp/$f")" ]
				ok $? "$s $layout: PebbleOS.nanoapp/$f is the kit's"
			done
		else
			[ ! -e "$I/Apps/PebbleOS.nanoapp" ]; ok $? "$s pack: no PebbleOS.nanoapp folder made"
		fi
		if [ $layout != folder ]; then
			[ "$(sha "$I/Apps/Executables/PebbleOS.hbapp")" = "$(kit_sha Apps/Executables/PebbleOS.hbapp)" ]
			ok $? "$s $layout: Executables/PebbleOS.hbapp is the kit's"
			[ "$(sha "$I/Apps/Icons/PebbleOS.bin")" = "$(kit_sha Apps/Icons/PebbleOS.bin)" ]
			ok $? "$s $layout: Icons/PebbleOS.bin is the kit's"
		else
			[ ! -e "$I/Apps/Executables/PebbleOS.hbapp" ] && [ ! -e "$I/Apps/Icons/PebbleOS.bin" ]
			ok $? "$s folder: nothing put in Executables or Icons"
		fi
		[ "$(cat "$I/Apps/AllApps-B.pack")" = keep ]; ok $? "$s $layout: the launcher's pack left alone"
		[ -z "$(find "$I" -name '._*' -o -name '*.part')" ]; ok $? "$s $layout: no ._ or .part files left"
		[ ! -e "$I/Apps/Data/PebbleOS/apps" ]; ok $? "$s $layout: no apps folder when get-pebble-apps.sh was not run"

		out=$(run "$sh_cmd" "$I"); r=$?
		[ $r != 0 ] && echo "$out" | grep -q 'already copied'; ok $? "$s $layout: a second copy is refused"

		out=$(run "$sh_cmd" "$I" --undo); r=$?
		echo "$out" | grep -q PEBBLEV33_UNDO_OK; ok $((r + $?)) "$s $layout: --undo ends with PEBBLEV33_UNDO_OK"
		[ "$(tree_sums "$I")" = "$before" ]; ok $? "$s $layout: --undo puts back exactly what was there"
	done

	# neither layout: stop before changing anything
	I=$T/ipod-none; rm -rf "$T/orig"; fake_ipod "$I" none; fresh_backup "$I"; before=$(tree_sums "$I")
	out=$(run "$sh_cmd" "$I"); r=$?
	[ $r != 0 ] && echo "$out" | grep -q "STOPPED: PebbleOS is not on this iPod's Home"; ok $? "$s none: copy stops"
	[ "$(tree_sums "$I")" = "$before" ] && { [ ! -d "$T/orig/pebble-v3-3" ] || [ -z "$(ls -A "$T/orig/pebble-v3-3" 2>/dev/null)" ]; }
	ok $? "$s none: nothing changed"

	# no backup from the last 2 hours: stop
	I=$T/ipod-gate; rm -rf "$T/orig"; fake_ipod "$I" folder; fresh_backup "$I"
	touch -t 202001010000 "$T/backups/20261203-150021/backup.json"; before=$(tree_sums "$I")
	out=$(run "$sh_cmd" "$I"); r=$?
	[ $r != 0 ] && echo "$out" | grep -q 'no backup from the last 2 hours'; ok $? "$s: an old backup stops the copy"
	[ "$(tree_sums "$I")" = "$before" ]; ok $? "$s: the old-backup stop changed nothing"

	# watch faces and apps (as mac/get-pebble-apps.sh leaves them; stand-ins here,
	# no network): copied with the rest, taken away again by --undo
	K2=$T/kit-apps; rm -rf "$K2"; cp -R "$KIT" "$K2"; mkdir -p "$K2/iPod/Apps/Data/PebbleOS/apps"
	echo face > "$K2/iPod/Apps/Data/PebbleOS/apps/Face.pbw"; echo game > "$K2/iPod/Apps/Data/PebbleOS/apps/Game.pbw"
	{ echo "$(sha "$K2/iPod/Apps/Data/PebbleOS/apps/Face.pbw")  iPod/Apps/Data/PebbleOS/apps/Face.pbw"
	  echo "$(sha "$K2/iPod/Apps/Data/PebbleOS/apps/Game.pbw")  iPod/Apps/Data/PebbleOS/apps/Game.pbw"
	  echo "0000000000000000000000000000000000000000000000000000000000000000  iPod/Apps/Data/PebbleOS/apps/NotMade.pbw"; } > "$K2/apps-SHA256SUMS.txt"
	I=$T/ipod-apps; rm -rf "$T/orig"; fake_ipod "$I" folder; fresh_backup "$I"; before=$(tree_sums "$I")
	out=$(IPOD_VOLUME=$I IPOD_ORIGINALS=$T/orig NABASE_BACKUPS=$T/backups IPOD_TEST_DIR=1 IPOD_FREE_KB=999999 \
		$sh_cmd "$K2/copy-pebble.sh" 2>&1); r=$?
	echo "$out" | grep -q PEBBLEV33_COPY_OK; ok $((r + $?)) "$s apps: copy with the apps ends with PEBBLEV33_COPY_OK"
	[ "$(cat "$I/Apps/Data/PebbleOS/apps/Face.pbw")" = face ] && [ "$(cat "$I/Apps/Data/PebbleOS/apps/Game.pbw")" = game ]
	ok $? "$s apps: the apps are on the iPod"
	[ ! -e "$I/Apps/Data/PebbleOS/apps/NotMade.pbw" ]; ok $? "$s apps: one listed but not made is left out"
	out=$(IPOD_VOLUME=$I IPOD_ORIGINALS=$T/orig NABASE_BACKUPS=$T/backups IPOD_TEST_DIR=1 IPOD_FREE_KB=999999 \
		$sh_cmd "$K2/copy-pebble.sh" --undo 2>&1); r=$?
	echo "$out" | grep -q PEBBLEV33_UNDO_OK; ok $((r + $?)) "$s apps: --undo ends with PEBBLEV33_UNDO_OK"
	[ "$(tree_sums "$I" | grep -v '/apps$')" = "$before" ] && [ ! -e "$I/Apps/Data/PebbleOS/apps/Face.pbw" ]
	ok $? "$s apps: --undo takes the apps away again"
	echo x >> "$K2/iPod/Apps/Data/PebbleOS/apps/Game.pbw"
	I=$T/ipod-apps2; rm -rf "$T/orig"; fake_ipod "$I" folder; fresh_backup "$I"; before=$(tree_sums "$I")
	out=$(IPOD_VOLUME=$I IPOD_ORIGINALS=$T/orig NABASE_BACKUPS=$T/backups IPOD_TEST_DIR=1 IPOD_FREE_KB=999999 \
		$sh_cmd "$K2/copy-pebble.sh" 2>&1); r=$?
	[ $r != 0 ] && echo "$out" | grep -q 'STOPPED'; ok $? "$s apps: a damaged app stops the copy"
	[ "$(tree_sums "$I")" = "$before" ]; ok $? "$s apps: the damaged-app stop changed nothing"

	# a damaged kit file: stop before changing anything
	D=$T/kit-damaged; rm -rf "$D"; cp -R "$KIT" "$D"
	echo x >> "$D/iPod/Apps/PebbleOS.nanoapp/app.hbapp"
	I=$T/ipod-damaged; rm -rf "$T/orig"; fake_ipod "$I" folder; fresh_backup "$I"; before=$(tree_sums "$I")
	out=$(IPOD_VOLUME=$I IPOD_ORIGINALS=$T/orig NABASE_BACKUPS=$T/backups IPOD_TEST_DIR=1 IPOD_FREE_KB=999999 \
		$sh_cmd "$D/copy-pebble.sh" 2>&1); r=$?
	[ $r != 0 ] && echo "$out" | grep -q 'STOPPED'; ok $? "$s: a damaged kit file stops the copy"
	[ "$(tree_sums "$I")" = "$before" ]; ok $? "$s: the damaged-kit stop changed nothing"
done
echo "$pass passed, $fail failed"
[ $fail = 0 ]
