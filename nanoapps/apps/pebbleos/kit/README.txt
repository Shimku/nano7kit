PebbleOS v3 on the iPod's Home (kit pebble-v3-2)
===============================================

Only use this on your own iPod.

New in pebble-v3-2 (3 Dec)
  pebble-v3 stopped on the iPod: it looked for PebbleOS in the launcher's
  pack (Apps/Executables), but this iPod has it as a Home folder,
  Apps/PebbleOS.nanoapp, like the OS tiles. This kit carries v3 both ways
  and replaces whichever is there (both, if both are); for the folder it
  brings the three files ./start package pebbleos makes (app.hbapp, an
  icon, and manifest.napp, which holds the runtime version and the app's
  size and checksum).

What it is
  The PebbleOS app on your Home Screen now is one of GrokBot's builds of
  the real PebbleOS (Core Devices, Apache-2.0). This kit replaces it with
  v3, the same PebbleOS with:
  - Stopwatch and Timer apps;
  - Music: play/pause, next and previous for the iPod's own player;
  - the iPod's battery level in Settings;
  - Pebble apps and watchfaces from .pbw files put in the iPod's
    Apps/Data/PebbleOS/apps folder (none come with this kit).
  The watch screen is Pebble Time 2's, 200 x 228 pixels, drawn at its own
  size in the middle of the iPod's 240 x 432 screen with a frame around
  it, and the Pebble buttons are touch areas (BACK top left, UP top right,
  tap the watch for SELECT, DOWN under the watch).
  No phone link (no notifications, weather or phone apps), no vibration.

  v3 has run in the NanoApps emulator only (GrokBot's tests, and the
  launcher's own loader); v1/v2 ran on this iPod. This kit is the first
  time v3 runs on an iPod.

Install (personal Mac, iPod in Disk Mode)
  source ~/nano7/env.sh
  cd ~/nano7/nano7kit-nabase && ./start nabase backup     (NABASE_BACKUP_OK)
  sh ~/nano7-tests/pebble-v3-2/copy-pebble.sh --check       (PEBBLEV32_CHECK_DONE)
  sh ~/nano7-tests/pebble-v3-2/copy-pebble.sh               (PEBBLEV32_COPY_OK)
  diskutil eject /Volumes/IPOD
  It replaces the three files in Apps/PebbleOS.nanoapp (or, on an iPod
  that has PebbleOS in the launcher's pack, Apps/Executables/PebbleOS.hbapp
  and Apps/Icons/PebbleOS.bin) and the resource files in
  Apps/Data/PebbleOS/flash, after saving the old ones in
  ~/nano7-tests/ipod-originals/pebble-v3-2/. The Home Screen's app list is
  not changed.

Take it off again
  sh ~/nano7-tests/pebble-v3-2/copy-pebble.sh --undo        (PEBBLEV32_UNDO_OK)

What to check on the iPod
  1. PebbleOS starts (TicToc). Tap the watch: the launcher. Is there a
     Stopwatch and a Timer? Does the Stopwatch count?
  2. Music: does play/pause start the iPod's song?
  3. Settings: does it show the battery?
  4. Home leaves PebbleOS as before.
  Photos of anything odd.

The resource files hold fonts and images from PebbleOS's build; keep this
kit to yourself (not in a public place).
