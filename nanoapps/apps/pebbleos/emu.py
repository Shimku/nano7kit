#!/usr/bin/env python3
"""Run the hosted PebbleOS .hbapp in Unicorn under device-like host conditions.

Loads the image the way the resident does (HRL1 plus the ABS32 table),
calls payload_entry, then the raw-surface frame function. The OS heap,
file system, clock and buttons are the same hooks the NanoApps SDK uses
on the nano 7G. Writes stay under /Apps/Data/PebbleOS/.

Usage:
  emu.py APP.hbapp OUTDIR [script] [--os-blocks 2.0,1.0,0.9] [--fs-dir DIR] [--save-fs DIR]
  script lines: a frame count, `shot NAME`, `press KEY`, `release KEY`,
  `click KEY` (KEY is back, up, select or down), `hw KEY` (home, play,
  volup, voldown), `media playing|paused|stopped`, `battery LEVEL [charging]`
  (LEVEL 0 to 15), `accel X Y Z` (milli-g, iPod axes), `relaunch`
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

KIT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(KIT))

from pocketjs.emu import (  # noqa: E402
    BATTERY,
    BASE,
    FB,
    H,
    SHARED,
    STACK_TOP,
    W,
    Emu,
    relocated,
)

DATA_PREFIX = "/Apps/Data/PebbleOS/"
# hb_media.c next and previous track (the dry run base only has play/pause).
A_SMP_NEXT, A_MP_GET, A_MP_PREV = 0x08267524, 0x08414F40, 0x081F8C9C
MP_OBJ = 0x08F0E100
AUX_OFFSET = 24  # hb_shared.aux_block: magic, version, touch[4]


class PebbleEmu(Emu):
    """PocketJS dry run with PebbleOS data paths and an A-profile CPU close to the A5."""

    def __init__(self, *args, **kwargs):
        super().__init__(*args, **kwargs)
        try:
            from unicorn.arm_const import UC_CPU_ARM_CORTEX_A7

            # Unicorn has no Cortex-A5 model. A7 is the same ARMv7-A
            # family the image was built for (Thumb-2, VFPv4-D16 / soft).
            self.uc.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A7)
        except Exception:
            pass
        self.add_parents(DATA_PREFIX + "flash/x")
        self.dirs.add("/Apps")
        self.dirs.add("/Apps/Data")
        self.dirs.add("/Apps/Data/PebbleOS")
        self.dirs.add("/Apps/Data/PebbleOS/flash")
        from unicorn import UC_HOOK_CODE

        for address in (A_SMP_NEXT, A_MP_GET, A_MP_PREV):
            self.uc.mem_write(address, b"\x70\x47")  # bx lr
            self.uc.hook_add(UC_HOOK_CODE, self.track_call, begin=address, end=address)

    def track_call(self, uc, address, size, _):
        from unicorn.arm_const import UC_ARM_REG_R0

        if address == A_MP_GET:
            uc.reg_write(UC_ARM_REG_R0, MP_OBJ)
            return
        name = "next" if address == A_SMP_NEXT else "prev"
        self.media_calls.append(name)
        self.media_state = 1
        print(f"media: {name}", flush=True)

    def battery(self, level: int, charging: bool) -> None:
        self.uc.mem_write(BATTERY, struct.pack("<I", 6 if charging else 1))
        self.uc.mem_write(BATTERY + 0x0C, struct.pack("<I", level))

    def writable(self, path):
        if not str(path).startswith(DATA_PREFIX):
            raise RuntimeError(f"the app wrote outside {DATA_PREFIX}: {path}")

    # The Pebble keys are touch areas (pebbleos.c key_at): BACK top left,
    # UP top right, SELECT the watch, DOWN below it.
    _TOUCH = {"back": (48, 48), "up": (168, 48), "select": (120, 216), "down": (120, 370)}

    def button(self, name: str, down: bool) -> None:
        x, y = self._TOUCH[name]
        self.touch(x, y, down)

    # The iPod's own buttons, which the app must ignore. Volume buttons are
    # active-low on GPIO port 5; Home and Play/Pause use the OS key-state
    # cache (same addresses as hb_button.c).
    _SKEYS = 0x089A54A0
    _KEYDATA = 24
    _GPIO_PDAT5 = 0x3CF00000 + 5 * 0x20 + 4
    _HW = {"home": ("skey", 1), "play": ("skey", 6), "volup": ("gpio", 0), "voldown": ("gpio", 1)}

    def hw_button(self, name: str, down: bool) -> None:
        kind, code = self._HW[name]
        if kind == "gpio":
            cur = struct.unpack("<I", bytes(self.uc.mem_read(self._GPIO_PDAT5, 4)))[0]
            cur = cur & ~(1 << code) if down else cur | (1 << code)
            self.uc.mem_write(self._GPIO_PDAT5, struct.pack("<I", cur))
        else:
            self.uc.mem_write(self._SKEYS + code * self._KEYDATA, bytes((1 if down else 0,)))


def load_fs_dir(host: Path) -> tuple[dict[str, bytearray], set[str]]:
    data: dict[str, bytearray] = {}
    dirs: set[str] = set()
    if not host.is_dir():
        return data, dirs
    for f in sorted(host.rglob("*")):
        rel = f.relative_to(host).as_posix()
        if f.is_dir():
            dirs.add(DATA_PREFIX + rel)
        elif f.is_file():
            data[DATA_PREFIX + rel] = bytearray(f.read_bytes())
    return data, dirs


def classify_frame(raw: bytes) -> str:
    """Name the 240x432 BGRA frame: low-memory, stub, or a painted panel."""
    if len(raw) < W * H * 4:
        return "short"
    bg = raw[0:4]
    # Low-memory fill is 0x101418 with alpha 0xff, stored BGRA.
    if bg == bytes((0x18, 0x14, 0x10, 0xFF)):
        # Look for the red "NOT ENOUGH MEMORY" ink (0xff5555).
        if bytes((0x55, 0x55, 0xFF, 0xFF)) in raw:
            return "low-memory"
        # Amber 0xffaa00: no resources. Blue 0x55aaff: kernel stopped.
        if bytes((0x00, 0xAA, 0xFF, 0xFF)) in raw:
            return "no-resources"
        if bytes((0xFF, 0xAA, 0x55, 0xFF)) in raw:
            return "stopped"
        return "message-plain"
    # Stub status fill is 0x0a0a0a; orange title 0xff4700.
    if bg == bytes((0x0A, 0x0A, 0x0A, 0xFF)) and bytes((0x00, 0x47, 0xFF, 0xFF)) in raw:
        return "stub"
    # Launcher selection is RGB 0,168,248, stored BGRA.
    if bytes((0xF8, 0xA8, 0x00, 0xFF)) in raw:
        return "launcher"
    # The 200x228 panel is centred at (20, 102).
    x0, y0, pw, ph = 20, 102, 200, 228
    colours = set()
    for y in range(y0, y0 + ph):
        row = raw[(y * W + x0) * 4 : (y * W + x0 + pw) * 4]
        for i in range(0, len(row), 4):
            colours.add(row[i : i + 4])
            if len(colours) > 8:
                return "watchface"
    # The boot splash is a near-white panel with the pebbleOS mark and
    # a thin progress bar (two or three panel colours, dark bezel).
    if bg == bytes((0x0A, 0x0A, 0x0A, 0xFF)) and 2 <= len(colours) <= 3:
        return "splash"
    if len(colours) >= 3:
        return "watchface"
    return f"panel-{len(colours)}"


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("app")
    ap.add_argument("outdir")
    ap.add_argument("script", nargs="?")
    ap.add_argument("--largest", type=int, default=3 * 1024 * 1024)
    ap.add_argument(
        "--os-blocks",
        default=None,
        help="OS free blocks in MiB, for example 2.0,1.0,0.9 (3.9 free / 2.0 largest)",
    )
    ap.add_argument("--fs-dir", default=None, help="host tree copied to /Apps/Data/PebbleOS/")
    ap.add_argument("--save-fs", default=None, help="write /Apps/Data/PebbleOS/ back to this host folder")
    ap.add_argument("--heartbeat-us", type=int, default=20000)
    ap.add_argument("--words", action="append", default=[],
                    help="OFFSET:COUNT, print COUNT words at image offset OFFSET (hex) at the end")
    a = ap.parse_args(argv)

    out = Path(a.outdir)
    out.mkdir(parents=True, exist_ok=True)
    script = Path(a.script).read_text() if a.script else "90\nshot watchface\n"
    regions = [int(float(v) * 1024 * 1024) for v in a.os_blocks.split(",")] if a.os_blocks else None
    data, extra_dirs = load_fs_dir(Path(a.fs_dir)) if a.fs_dir else ({}, set())
    emu = PebbleEmu(a.app, a.largest, (), a.heartbeat_us, regions, None, data)
    emu.dirs.update(extra_dirs)
    if regions:
        print(
            f"OS heap model: blocks {a.os_blocks} MiB; image arena {emu.image_span:,} bytes; "
            f"then free {emu.heap.free_total():,}, largest {emu.heap.largest():,}"
        )

    frame_fn = emu.call(BASE + emu.entry, [0, FB, W, H, SHARED])
    print(f"stack: payload_entry {STACK_TOP - 16 - emu.min_sp_call:,} bytes")
    if not frame_fn:
        print("payload_entry refused the launch")
        raw = bytes(emu.uc.mem_read(FB, W * H * 4))
        kind = classify_frame(raw)
        emu.png(out / "refused.png")
        print(f"refused frame is {kind}")
        return 1

    frames = 0
    for line in script.splitlines():
        words = line.split("#")[0].split()
        if not words:
            continue
        if words[0] == "shot":
            path = out / f"{words[1]}.png"
            emu.png(path)
            raw = bytes(emu.uc.mem_read(FB, W * H * 4))
            kind = classify_frame(raw)
            print(f"{words[1]}: frame {frames} ({kind})")
            (out / f"{words[1]}.kind").write_text(kind + "\n")
            continue
        if words[0] == "media":
            # The iPod's player: playing, paused, stopped or none.
            emu.media_state = {"playing": 1, "paused": 2, "stopped": 0}[words[1]]
            continue
        if words[0] == "battery":
            emu.battery(int(words[1]), len(words) > 2 and words[2] == "charging")
            continue
        if words[0] == "accel":
            # milli-g in the iPod's axes (hb_sdk.h), stored as 1/65536 g.
            x, y, z = (int(v) * 65536 // 1000 for v in words[1:4])
            emu.accel(x, y, z)
            continue
        if words[0] == "relaunch":
            # The app is opened again without the launcher freeing its
            # aux block first (the worst case): payload_entry runs again.
            frame_fn = emu.call(BASE + emu.entry, [0, FB, W, H, SHARED])
            continue
        if words[0] == "press":
            emu.button(words[1], True)
            continue
        if words[0] == "release":
            emu.button(words[1], False)
            continue
        if words[0] == "hw":
            emu.hw_button(words[1], True)
            for _ in range(6):
                emu.call(frame_fn, [])
                frames += 1
            emu.hw_button(words[1], False)
            for _ in range(8):
                emu.call(frame_fn, [])
                frames += 1
            continue
        if words[0] == "click":
            emu.button(words[1], True)
            for _ in range(6):
                emu.call(frame_fn, [])
                frames += 1
            emu.button(words[1], False)
            for _ in range(8):
                emu.call(frame_fn, [])
                frames += 1
            continue
        n = int(words[0])
        for _ in range(n):
            emu.call(frame_fn, [])
            frames += 1

    if a.save_fs:
        import shutil as _sh
        dest = Path(a.save_fs)
        if dest.exists():
            _sh.rmtree(dest)
        dest.mkdir(parents=True)
        for path, body in emu.data.items():
            if path.startswith(DATA_PREFIX):
                f = dest / path[len(DATA_PREFIX):]
                f.parent.mkdir(parents=True, exist_ok=True)
                f.write_bytes(bytes(body))
    if emu.writes or emu.data:
        print(
            f"data.fs: {emu.writes} files written ({emu.bytes_written:,} bytes); "
            f"{len(emu.data)} paths under {DATA_PREFIX}"
        )
    print(f"OS heap: blocks held {len(emu.heap.blocks)} ({sum(emu.heap.blocks.values()):,} bytes)")
    for spec in a.words:
        off, count = spec.split(":")
        vals = struct.unpack(f"<{int(count)}I", bytes(emu.uc.mem_read(BASE + int(off, 16), 4 * int(count))))
        print(f"words at {off}: {' '.join(str(v) for v in vals)}")
    if emu.media_calls:
        print(f"media calls: {' '.join(emu.media_calls)}")
    aux = struct.unpack("<I", bytes(emu.uc.mem_read(SHARED + AUX_OFFSET, 4)))[0]
    print(f"aux block: {'set' if aux else 'none'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
