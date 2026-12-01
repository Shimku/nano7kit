# PebbleOS on the iPod nano 7G

PebbleOS (https://github.com/coredevices/PebbleOS, Apache-2.0, Core Devices
LLC and contributors) runs as one NanoApps app. The kernel, the launcher and
the watchfaces are the real PebbleOS code, fetched at a pinned commit
(94e3d98) when you build. It is not vendored here and not a lookalike. The
nano 7G board files and the small patches nano7kit applies to that tree are in
`nanoapps/apps/pebbleos/overlay` and `apply_overlay.py`.

Status: on an iPod nano 7G it boots to the TicToc watchface and the touch
keys work (hardware runs, 1 Dec 2026, v1 and v2). v3 adds Pebble apps and
watchfaces from `.pbw` files, Stopwatch, Timer, and the iPod's player,
battery and motion sensor; v3 has so far run only in the emulator that loads
the real `.hbapp` the way the launcher does.

## What runs

| Part | State | Evidence |
| --- | --- | --- |
| Launcher, Settings, Notifications, Alarms, Watchfaces, Workout, Health, Timeline | runs | emulator: menu scrolled end to end at both memory levels |
| TicToc, Kickstart and installed faces | runs | emulator: Watchfaces lists them, Select switches |
| Pebble apps and faces (`.pbw`) | runs in Samsa, slow in the emulator | emulator: 12 store `.pbw` installed at 3.9 MB / 2 MB; Timer+ opened and took Select |
| Stopwatch, Timer (nano apps) | runs | emulator: Timer opened, Down took a minute off |
| Music | play/pause, next, previous on the iPod's player | emulator: `media: next`, `media: prev` from the Music app |
| Battery | iPod level in Settings | emulator: level 12 of 15 shows 80% |
| Set Time / Set Date | kept as an offset from the iPod clock | emulator: an offset file moved the face by an hour |
| Motion sensor | fed from `hb_accel` | built; axis signs not checked on the iPod |
| Notifications, weather, phone apps | no data | no phone link: Bluetooth is not reachable from a NanoApps app |
| Vibration | none | the nano 7G has no motor |
| Microphone, speaker | none | not reachable from the SDK |
| Backlight | the iPod's own | the iPod dims the screen as it does for every app |

## Screens and buttons

The nano is 240x432. PebbleOS draws the Emery (Pebble Time 2) screen, 200x228,
at 1x in the middle with a dark bezel around it. 2x would not fit.

The Pebble buttons are touch areas around the watch, each labelled on
screen:

| Pebble | nano 7G |
| --- | --- |
| Back | BACK, top left |
| Up | UP, top right |
| Select | tap the watch |
| Down | DOWN, under the watch |

A finger on an area presses that Pebble button and lifting it lets go, so a
long press on the watch is a long Select.

The iPod's own buttons are not used. The first hardware run mapped them
(Play/Pause to Select, volume to Up and Down, Home to Back), and the iPod
software acted on every press as well: the volume overlay, Play/Pause
sometimes opening Music, Home leaving the app. The SDK only reads button
state (`nanoapps/sdk/hb_button.c`: the OS key-state cache and the volume
GPIOs) and has no way to take a press away from the iPod software. Neither
does the Launcher: it filters only its own timer and Home refresh messages
(`hb_rec_gc_msg_hook`, `hb_home_message_hook` in
`nanoapps/system/silver_resident_na/silver_resident.c`). The other apps
use touch for the same reason (`nanoapps/sdk/hb_ui.c`: touch for the app,
buttons only to leave). Home leaves PebbleOS like any NanoApps app.

Stills from the emulator, all 240x432, are in
`nanoapps/apps/pebbleos/screenshots/`:

- `splash-240x432.png`: the PebbleOS boot screen
- `watchface-tictoc-240x432.png`: TicToc, the default face
- `launcher-240x432.png`: the launcher after a tap on the watch
- `low-memory-240x432.png`: the NOT ENOUGH MEMORY screen
- `no-resources-240x432.png`: shown when `/Apps/Data/PebbleOS` is missing
- `stopped-240x432.png`: shown when the kernel asks to reset

## Memory

The app has to run at both levels the launcher sees:

- tight: about 3.9 MB free, 2 MB largest block
- roomy: about 6 MB free, 4 MB largest block

The launcher puts the whole image in one block: 1.72 MB of span (0.98 MB of
code and data, the rest is .bss with the fiber stacks, the app and worker
RAM, a 16 KiB host stack for Samsa and one 64 KiB flash bank). The `.hbapp`
file is about 1.05 MB. After that the app takes one more block, the app's
aux block, which the launcher frees when you leave: the 384 KiB kernel heap,
Samsa's scratch area and arena (256, 192 or 128 KiB each, the largest that
fits) and up to three more 64 KiB flash banks. At the tight level the aux
block is 960 KiB (192 KiB each); at the roomy level 1088 KiB. If the largest
block cannot hold 512 KiB, the app shows NOT ENOUGH MEMORY and does not start
the kernel. Pause music or close other apps and open it again.

The Linux and NanoEmu work uses other levels (62 MB, and 58 MB with
Bluetooth on); those are the whole machine's RAM under Linux, not what a
NanoApps app gets from the iPod software, so they do not apply here.

## Flash and saved state

PebbleOS expects a 4 MiB flash chip. Here it is a set of 64 KiB files under
`/Apps/Data/PebbleOS/flash/`, named by bank (`00.bin` to `3f.bin`):

- banks `00` to `0c`: system resources (fonts, icons, the boot logo), built
  from the fetched tree and copied by `./start nabase add PebbleOS`
- banks `20` to `3d`: the PebbleOS file system (settings, installed apps),
  made when PebbleOS first starts

A bank file that is missing reads as erased flash. Banks are kept in RAM and
written back once per frame at most, and a bank that is fully erased is
deleted rather than written. A boot with no saved state writes about 2.5 MB
while PebbleOS formats its file system; later boots write a few banks.

If `/Apps/Data/PebbleOS` is missing or a resource bank is missing, the app
shows NO RESOURCES and does not start the kernel. If the resources are there
but damaged, PebbleOS finds the bad checksum and asks to reset; the app then
shows STOPPED. Junk in the file system banks is fine: PebbleOS formats them
again and boots.

## How it is built

- The kernel runs on one NanoApps thread. Its threads are fibers switched
  with a small setjmp/longjmp pair in Thumb assembly on the kernel's own
  stacks. Nothing comes from a host libc or pthreads.
- Kernel and app are compiled with `-mcpu=cortex-a5 -mfpu=vfpv4-d16
  -mfloat-abi=soft`, newlib-nano, and linked with `pebbleos.ld` into a
  relocatable image that `mkrelocapp` packs as an HRL1 `.hbapp`. ARM unwind
  tables are discarded, so there is no host libc unwinder in the image.
  Soft float means no FPU registers are used at all.
- The launcher may open the app again in the image it already loaded. .bss
  is cleared on every launch; .data (6.5 KB) is copied aside when the app is
  loaded and put back on later launches, so the kernel always starts clean.
- Bluetooth and the phone app link are compiled out. The iPod's battery,
  motion sensor and player reach PebbleOS through its simulator drivers
  (`pebble/apps/system/nano/nano_devices.c`), fed once per frame by the host.
  Player commands run on the NanoApps thread after the kernel's turn, never
  on a kernel fiber.

## Apps and watchfaces

`.pbw` files in `/Apps/Data/PebbleOS/apps/` are installed each time
PebbleOS starts, one per frame, by PebbleOS's own `samsa_pbw_install`. An
app already installed at the same version is skipped. Installing does not
open the app or change the face. What happened is written to
`/Apps/Data/PebbleOS/apps-log.txt`. A `.pbw` is read whole into memory, so
`nanoapps/apps/pebbleos/slim_pbw.py` keeps only the platform folder this
build uses (most become 10 to 40 KB); the kit's copy script does the same.
Apps run in Samsa, PebbleOS's Thumb interpreter, on a separate 16 KiB host
stack. Apps that need the phone open but get no data.

## Tests

`tests/test_pebbleos.py` runs the built `.hbapp` in Unicorn
(`nanoapps/apps/pebbleos/emu.py`). The image is loaded and relocated from the
HRL1 file as the launcher does it, the OS heap is modelled as the real block
sizes, and the app reaches the OS only through the NanoApps SDK hooks.
Unicorn has no Cortex-A5 model, so it runs as a Cortex-A7; a disassembly
check makes sure nothing uses NEON or the registers the A5 does not have.

It checks:

- the image is HRL1, under 1.8 MB of span, and has the kernel linked in
- no unwinder tables or unwinder symbols, no NEON, no d16 to d31
- boot to the watchface at 3.9 MB / 2 MB and at 6 MB / 4 MB
- a tap on the watch opens the launcher, BACK goes back, DOWN opens the
  timeline, and the iPod's own buttons change nothing
- opening the app again in the same image boots again and does not leak
- first boot with no save, second boot from the saved state, and a corrupt
  save
- no flash files, a missing resource bank and damaged resources each give a
  clean screen
- the NOT ENOUGH MEMORY screen when the largest block is 256 KB
- the Music app sends next and previous to the iPod's player
- Timer opens from the menu and takes a key
- with `PEBBLEOS_TEST_PBWS` set to a folder of `.pbw` files (not in the
  repo): all install at 3.9 MB / 2 MB, and the next boot skips them

This is a host dry run. It says nothing about speed on the nano, the real
file system's write speed, or how the touch areas feel. Samsa apps are very
slow under Unicorn (an interpreter inside an emulator); their speed on the
nano is not measured yet. PebbleOS ignores keys while a window slides in
(`compositor_is_animating` in `kernel/event_loop.c`). In the emulator that
slide takes up to about 150 frames, so a tap sooner than that is dropped;
200 frames after opening, the first tap is taken.

## Build and install

You need `arm-none-eabi-gcc` (14 or later, from `./start deps`), `cmake`,
Python 3 and git. `./start pebbleos deps` makes `build/pbl-venv` with the
Python tools the PebbleOS build uses.

```
./start pebbleos fetch
./start sdk build pebbleos
./start nabase add "PebbleOS"
```

`./start sdk build pebbleos` fetches and patches the pinned tree if needed,
builds the kernel, stages the resource banks in
`untether/artifacts/extra/Data/PebbleOS`, and links the `.hbapp`. It refuses
to finish if the kernel is not in the image. `./start nabase add` (iPod in
Disk Mode, NanoApps base) copies the app and the resource banks. It does not
touch the file system banks, so your watch settings survive a reinstall. Use
`nabase add`, not `./start apps add`, on the NanoApps base.

`./start pebbleos build` does the same as `./start sdk build pebbleos`, and
`./start pebbleos status` shows the pinned commit and what is built.

## Credits

PebbleOS is Apache-2.0. The fetched tree keeps its LICENSE and NOTICE files;
`nanoapps/apps/pebbleos/NOTICE` and `CREDITS.md` name it. Files in the
overlay that are new for the nano carry their own SPDX headers.
