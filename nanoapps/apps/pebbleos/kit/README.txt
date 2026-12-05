PebbleOS v3 on the iPod's Home (kit pebble-v3-3)
===============================================

Only use this on your own iPod.

Seen on the iPod (eighth test, 4 Dec): faces and apps work. Pebble Bowling
sits a bit off-centre: that is the app itself. The nano runs PebbleOS as
the big Pebble (Emery, 200 x 228), and Bowling's Emery build carries the
same 144 x 168 pictures as its build for the small Pebble, so it draws them
off-centre on the bigger screen (most likely the same on a Pebble Time 2).

New in pebble-v3-3 (4 Dec, after the seventh iPod test)
  - Watch faces and apps: 8 faces (BCD minimalist, F91w, Pixely,
    Concentribble, Moto Maker, NDS Pebble, 24, Shapes) and 3 apps (Timer+,
    Pebble Bowling, Tea's Ready), from Rebble's app store archive. They are
    not in this kit: sh mac/get-pebble-apps.sh downloads them on this Mac,
    checks each one, keeps only the part the iPod uses (12 to 38 KB each)
    and puts them in this folder; copy-pebble.sh then copies them to the
    iPod with the rest (Apps/Data/PebbleOS/apps), and --undo takes them
    away again. PebbleOS installs them while it starts; they appear in the
    launcher (apps) and under Watchfaces. They were chosen from Rebble's
    most-loved lists: a build for a rectangular Pebble, no location or
    health data. Their settings pages are on a phone, so they run with
    their own defaults. Their authors' own terms apply.
    In the emulator (PebbleOS's own test, 4 Dec) all 11 installed at the
    iPod's memory and the next start skipped them as already installed;
    nothing of them ran on an iPod yet.
  - The two how-to lines under the watch ("TAP THE WATCH TO SELECT",
    "HOME BUTTON LEAVES PEBBLEOS") are gone.
  - Music still shows no song title: NanoApps gives apps the player's
    state and play/pause/next/previous, not what is playing.

Earlier (pebble-v3-2, 3 Dec)
  pebble-v3 stopped on the iPod: it looked for PebbleOS in the launcher's
  pack (Apps/Executables), but this iPod has it as a Home folder,
  Apps/PebbleOS.nanoapp, like the OS tiles. The kit carries v3 both ways
  and replaces whichever is there (both, if both are). It worked on the
  iPod (4 Dec): TicToc, the launcher, Stopwatch, Timer, Music
  (play/pause), battery in Settings.

What it is
  The real PebbleOS (Core Devices, Apache-2.0) as a NanoApps app, with:
  - Stopwatch and Timer apps;
  - Music: play/pause, next and previous for the iPod's own player;
  - the iPod's battery level in Settings;
  - Pebble apps and watchfaces from .pbw files in the iPod's
    Apps/Data/PebbleOS/apps folder (see above).
  The watch screen is Pebble Time 2's, 200 x 228 pixels, drawn at its own
  size in the middle of the iPod's 240 x 432 screen with a frame around
  it, and the Pebble buttons are touch areas (BACK top left, UP top right,
  tap the watch for SELECT, DOWN under the watch).
  No phone link (no notifications, weather or phone apps), no vibration.

Install (personal Mac)
  sh ~/nano7-tests/pebble-v3-3/mac/get-pebble-apps.sh         (PEBBLE_APPS_OK; no iPod needed)
  Then, iPod in Disk Mode:
  source ~/nano7/env.sh
  cd ~/nano7/nano7kit-nabase && ./start nabase backup     (NABASE_BACKUP_OK)
  sh ~/nano7-tests/pebble-v3-3/copy-pebble.sh --check       (PEBBLEV33_CHECK_DONE)
  sh ~/nano7-tests/pebble-v3-3/copy-pebble.sh               (PEBBLEV33_COPY_OK)
  diskutil eject /Volumes/IPOD
  It replaces the three files in Apps/PebbleOS.nanoapp (or, on an iPod
  that has PebbleOS in the launcher's pack, Apps/Executables/PebbleOS.hbapp
  and Apps/Icons/PebbleOS.bin) and the resource files in
  Apps/Data/PebbleOS/flash, and adds the faces and apps, after saving the
  old files in ~/nano7-tests/ipod-originals/pebble-v3-3/. The Home
  Screen's app list is not changed. Without get-pebble-apps.sh the kit
  copies no faces or apps (the rest works the same).

Take it off again
  sh ~/nano7-tests/pebble-v3-3/copy-pebble.sh --undo        (PEBBLEV33_UNDO_OK)

What to check on the iPod
  1. PebbleOS starts (TicToc). The first start after the copy installs the
     faces and apps: it may take longer.
  2. Tap the watch: the launcher. Are Timer+, Pebble Bowling and Tea's
     Ready there? Open each: does it draw, do the touch keys work?
  3. Watchfaces: are the 8 new faces listed? Pick two or three: do they
     show the time?
  4. Music: play/pause as before. Home leaves PebbleOS.
  Photos of anything odd.

The resource files hold fonts and images from PebbleOS's build; keep this
kit to yourself (not in a public place).
