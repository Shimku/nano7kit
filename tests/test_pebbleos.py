# SPDX-License-Identifier: MIT
"""Checks for the hosted PebbleOS nano app (kernel host, memory screen, notices)."""

from pathlib import Path
import os
import sys
import unittest

ROOT = Path(__file__).resolve().parents[1]
APP = ROOT / "nanoapps" / "apps" / "pebbleos"
DOC = ROOT / "docs" / "PEBBLEOS.md"


class TestPebbleosShim(unittest.TestCase):
    def test_low_memory_screen_comes_before_host_start(self):
        src = (APP / "pebbleos.c").read_text()
        self.assertIn("NOT ENOUGH MEMORY", src)
        self.assertLess(src.index("NOT ENOUGH MEMORY"), src.index("pebbleos_host_start"))
        self.assertIn("PBL_NEED_LARGEST", src)
        # Do not start the kernel when the floor is missed.
        self.assertIn("s_low_mem", src)

    def test_touch_keys_and_no_ipod_buttons(self):
        # The iPod software acts on its own buttons whatever the app does
        # (hb_button.c only reads them), so the Pebble keys are labelled
        # touch areas and the app reads no hardware button.
        src = (APP / "pebbleos.c").read_text()
        for label in ('"BACK"', '"UP"', '"DOWN"'):
            self.assertIn(label, src)
        # no how-to lines under the keys (taken out 4 Dec, after the iPod test)
        self.assertNotIn("TAP THE WATCH TO SELECT", src)
        for key in ("PBL_KEY_BACK", "PBL_KEY_UP", "PBL_KEY_SELECT", "PBL_KEY_DOWN"):
            self.assertIn(key, src)
        self.assertNotIn("hb_button_pressed", src)

    def test_panel_is_pebble_size_centred_on_nano(self):
        header = (APP / "pebbleos_host.h").read_text()
        self.assertIn("#define PBL_PANEL_W 200", header)
        self.assertIn("#define PBL_PANEL_H 228", header)
        src = (APP / "pebbleos.c").read_text()
        self.assertIn("#define SCREEN_W 240", src)
        self.assertIn("#define SCREEN_H 432", src)
        self.assertIn("panel_x", src)

    def test_device_like_fpu_flags(self):
        mk = (APP / "Makefile").read_text()
        self.assertIn("vfpv4-d16", mk)
        self.assertIn("HB_FPU", mk)
        self.assertIn("cortex-a5", mk)
        self.assertIn("HB_CPU", mk)

    def test_apache_notice_and_no_vendor(self):
        notice = (APP / "NOTICE").read_text()
        self.assertIn("Apache License 2.0", notice)
        self.assertIn("does not vendor", notice)
        readme = (APP / "README.md").read_text()
        self.assertIn("fetched at build time", readme)
        self.assertIn("./start nabase add", readme)
        self.assertIn("not `./start apps add`", readme)

    def test_docs_list_device_like_tests(self):
        doc = DOC.read_text()
        self.assertIn("no host libc unwinder", doc)
        self.assertIn("vfpv4-d16", doc)
        self.assertIn("3.9 MB", doc)
        self.assertIn("2 MB", doc)
        self.assertIn("mkrelocapp", doc)
        self.assertIn("/Apps/Data/PebbleOS", doc)

    def test_no_em_dashes(self):
        for path in (APP / "pebbleos.c", APP / "README.md", APP / "emu.py", APP / "host_hal.c",
                     DOC, ROOT / "host" / "pebbleos.py"):
            text = path.read_text()
            self.assertNotIn("\u2014", text, msg=str(path))

    def test_pinned_commit(self):
        src = (ROOT / "host" / "pebbleos.py").read_text()
        self.assertIn("94e3d98daa0dfd6bd204ca1973f1b502eed07d5f", src)
        self.assertIn("https://github.com/coredevices/PebbleOS", src)
        self.assertIn("Apache-2.0", src)


class TestPebbleosV3Sources(unittest.TestCase):
    """Third-party apps (Samsa), the nano apps and the iPod devices."""

    def test_samsa_is_on_with_a_host_stack(self):
        conf = (APP / "overlay" / "pebble" / "boards" / "nano7_emery_normal.conf").read_text()
        self.assertIn("CONFIG_SAMSA=y", conf)
        patches = sorted(p.name for p in (APP / "patches").glob("*.patch"))
        self.assertEqual(patches[:2], ["01-samsa-host-stack.patch", "02-samsa-nano.patch"])
        two = (APP / "patches" / "02-samsa-nano.patch").read_text()
        self.assertIn("SAMSA_HOST_STACK_SIZE", two)
        self.assertIn("samsa_nano_set_app_buffers", two)
        # Installing does not launch the app or change the watchface.
        self.assertIn("samsa_nano_pbw_done", two)

    def test_overlay_fingerprint_covers_patches(self):
        src = (ROOT / "host" / "pebbleos.py").read_text()
        self.assertIn('"patches"', src)
        self.assertIn("libclang", src)

    def test_nano_apps_are_registered(self):
        src = (APP / "apply_overlay.py").read_text()
        for word in ("NANO_STOPWATCH", "NANO_TIMER", "nano_stopwatch_get_app_info",
                     "nano_timer_get_app_info", "CONFIG_NANO7"):
            self.assertIn(word, src)
        for name in ("stopwatch.c", "timer.c", "nano_devices.c"):
            self.assertTrue((APP / "overlay" / "pebble" / "apps" / "system" / "nano" / name).is_file())

    def test_ipod_devices_feed_the_kernel(self):
        host = (APP / "host_hal.c").read_text()
        for call in ("hb_battery_level_0_to_15", "hb_accel_read_milli_g", "hb_media_state",
                     "hb_media_toggle", "hb_media_next", "hb_media_prev", "pbl_nano_sensors",
                     "pbl_nano_media_take_command"):
            self.assertIn(call, host)
        # Player calls run on the NanoApps thread, after the kernel's turn.
        tick = host[host.index("void pebbleos_host_tick"):]
        self.assertLess(tick.index("pbl_nano_kernel_run"), tick.index("prv_media_out"))
        dev = (APP / "overlay" / "pebble" / "apps" / "system" / "nano" / "nano_devices.c").read_text()
        for call in ("music_set_connected_server", "pbl_charger_sim_set", "pbl_accel_sim_feed",
                     "event_put_isr"):
            self.assertIn(call, dev)

    def test_pbws_come_from_the_ipod_folder(self):
        host = (APP / "host_hal.c").read_text()
        self.assertIn('"/Apps/Data/PebbleOS/apps"', host)
        self.assertIn('"/Apps/Data/PebbleOS/apps-log.txt"', host)

    def test_slim_pbw_keeps_one_platform(self):
        import tempfile
        import zipfile
        sys.path.insert(0, str(APP))
        import slim_pbw
        with tempfile.TemporaryDirectory() as td:
            src, dst = Path(td) / "a.pbw", Path(td) / "b.pbw"
            with zipfile.ZipFile(src, "w") as z:
                for n in ("appinfo.json", "pebble-js-app.js", "emery/pebble-app.bin",
                          "emery/app_resources.pbpack", "basalt/pebble-app.bin", "chalk/pebble-app.bin"):
                    z.writestr(n, b"x" * 100)
            slim_pbw.slim(str(src), str(dst))
            with zipfile.ZipFile(dst) as z:
                self.assertEqual(sorted(z.namelist()),
                                 ["appinfo.json", "emery/app_resources.pbpack", "emery/pebble-app.bin"])
            with zipfile.ZipFile(src, "w") as z:
                for n in ("appinfo.json", "basalt/pebble-app.bin", "aplite/pebble-app.bin"):
                    z.writestr(n, b"x")
            slim_pbw.slim(str(src), str(dst))
            with zipfile.ZipFile(dst) as z:
                self.assertEqual(sorted(z.namelist()), ["appinfo.json", "basalt/pebble-app.bin"])


def _tool(name):
    """An arm-none-eabi binutil from PATH or the usual toolchain folders."""
    import shutil
    found = shutil.which(name)
    if found:
        return found
    for base in (Path.home() / "pebbleos-sdk-0.1.17" / "arm-none-eabi" / "bin",
                 Path("/opt/homebrew/bin"), Path("/usr/local/bin")):
        if (base / name).is_file():
            return str(base / name)
    return None


HBAPP = APP / "build" / "pebbleos.hbapp"
ELF = APP / "build" / "pebbleos.reloc.elf"
EMU = APP / "emu.py"
DATA = ROOT / "untether" / "artifacts" / "extra" / "Data" / "PebbleOS"
TIGHT = "2.0,1.0,0.9"   # 3.9 MB free, 2 MB largest block, before the image is placed
ROOMY = "4.0,1.0,1.0"   # 6 MB free, 4 MB largest block


class TestPebbleosImage(unittest.TestCase):
    """Static checks of the device .hbapp, when it is built."""

    @unittest.skipUnless(HBAPP.is_file(), "needs ./start sdk build pebbleos")
    def test_hbapp_is_mkreloc_and_under_2mb(self):
        import struct
        data = HBAPP.read_bytes()
        magic, entry, image, span, count, align = struct.unpack_from("<6I", data)
        self.assertEqual(magic, 0x314C5248)  # HRL1
        self.assertEqual(align, 16)
        self.assertGreater(image, 400 * 1024)
        self.assertGreater(count, 100)
        # The loader allocates `span` as one block. At the tight level the
        # largest block is 2 MB; keep about 0.25 MB of it free.
        self.assertLess(span, 1800 * 1024)
        self.assertEqual(len(data), 24 + image + count * 4)

    @unittest.skipUnless(ELF.is_file(), "needs ./start sdk build pebbleos")
    def test_real_kernel_is_linked(self):
        blob = ELF.read_bytes()
        for sym in (b"pbl_nano_kernel_start", b"pbl_posix_start", b"launcher_menu_app_get_app_info"):
            self.assertIn(sym, blob)

    @unittest.skipUnless(ELF.is_file() and _tool("arm-none-eabi-readelf"), "needs the build and readelf")
    def test_no_host_libc_unwinder(self):
        import subprocess
        out = subprocess.check_output([_tool("arm-none-eabi-readelf"), "-S", "-s", "-W", str(ELF)], text=True)
        self.assertNotIn(".ARM.exidx", out)
        self.assertNotIn(".ARM.extab", out)
        for sym in ("_Unwind_", "__gxx_personality", "__aeabi_unwind_cpp"):
            self.assertNotIn(sym, out)

    @unittest.skipUnless(ELF.is_file() and _tool("arm-none-eabi-objdump"), "needs the build and objdump")
    def test_cortex_a5_vfpv4_d16(self):
        import re
        import subprocess
        # Built -mcpu=cortex-a5 -mfpu=vfpv4-d16 -mfloat-abi=soft, so the
        # image must not touch NEON or d16-d31 (absent on the nano's A5).
        # Soft float emits no VFP code at all, which is checked here too.
        attrs = subprocess.check_output([_tool("arm-none-eabi-readelf"), "-A", str(ELF)], text=True)
        self.assertIn("Tag_CPU_arch: v7", attrs)
        self.assertIn("Application", attrs)
        self.assertIn("Thumb-2", attrs)
        self.assertNotIn("Advanced SIMD", attrs)
        dis = subprocess.check_output([_tool("arm-none-eabi-objdump"), "-d", str(ELF)], text=True)
        high = re.compile(r"\b(d(1[6-9]|2[0-9]|3[01])|q[0-9]+)\b")
        # objdump: "addr:<TAB>hex<TAB>mnemonic<TAB>operands". Data dumps have
        # no second tab, so they are not mistaken for instructions.
        insn = re.compile(r"^\s*[0-9a-f]+:\t[0-9a-f ]+\t([a-z][a-z0-9.]*)(.*)$", re.M)
        found = insn.findall(dis)
        self.assertGreater(len(found), 100000)
        vfp = [m + ops for m, ops in found if m.startswith("v")]
        self.assertEqual([v for v in vfp if high.search(v)], [])
        self.assertEqual(vfp, [])
        mk = (APP / "Makefile").read_text()
        for flag in ("cortex-a5", "vfpv4-d16", "soft"):
            self.assertIn(flag, mk)


class TestPebbleosInstall(unittest.TestCase):
    """What `./start nabase add PebbleOS` copies."""

    def test_port_data_goes_to_apps_data(self):
        sys.path.insert(0, str(ROOT))
        from host.ports import PORT_DATA, LARGE_GL
        self.assertEqual(PORT_DATA["PebbleOS"]["fat"], "/Apps/Data/PebbleOS")
        self.assertTrue(PORT_DATA["PebbleOS"]["required"])
        self.assertIn("PebbleOS", LARGE_GL)

    @unittest.skipUnless((DATA / "flash" / "00.bin").is_file(), "needs ./start sdk build pebbleos")
    def test_only_resource_banks_are_copied(self):
        sys.path.insert(0, str(ROOT))
        from host.ports import data_files
        files = data_files("PebbleOS")
        self.assertTrue(files)
        for f in files:
            self.assertEqual(f.parent.name, "flash", f)
            self.assertEqual(f.stat().st_size, 65536, f)
            # File system banks start at 0x20; a reinstall must not touch them.
            self.assertLess(int(f.stem, 16), 0x20, f)


def _run(td, name, script, os_blocks=None, fs=None, largest=None, save=None):
    import subprocess
    out = Path(td) / name
    out.mkdir(parents=True, exist_ok=True)
    (out / "script").write_text(script)
    cmd = [sys.executable, str(EMU), str(HBAPP), str(out), str(out / "script")]
    if os_blocks:
        cmd += ["--os-blocks", os_blocks]
    if largest:
        cmd += ["--largest", str(largest)]
    if fs is not None:
        cmd += ["--fs-dir", str(fs)]
    if save is not None:
        cmd += ["--save-fs", str(save)]
    return subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)


def _copy_data(dest):
    import shutil
    shutil.copytree(DATA, dest)
    return dest


@unittest.skipUnless(HBAPP.is_file() and (DATA / "flash" / "00.bin").is_file(),
                     "needs ./start sdk build pebbleos")
class TestPebbleosBoot(unittest.TestCase):
    """Unicorn runs of the device .hbapp: the image is loaded the way the
    launcher loads it, with the OS heap at both memory levels. The scenarios
    run in parallel once for the whole class."""

    @classmethod
    def setUpClass(cls):
        import tempfile
        cls._td = tempfile.TemporaryDirectory()
        td = Path(cls._td.name)
        flash = lambda d: d / "flash"
        fs_tight = _copy_data(td / "fs-tight")
        fs_roomy = _copy_data(td / "fs-roomy")
        fs_badres = _copy_data(td / "fs-badres")
        p = flash(fs_badres) / "05.bin"
        b = bytearray(p.read_bytes())
        b[100:4100] = b"\x5a" * 4000
        p.write_bytes(b)
        fs_short = _copy_data(td / "fs-short")
        (flash(fs_short) / "05.bin").unlink()
        fs_corrupt = _copy_data(td / "fs-corrupt")
        for bank in range(0x20, 0x24):
            # The file system partition starts at 2 MiB (bank 0x20).
            (flash(fs_corrupt) / f"{bank:02x}.bin").write_bytes(b"\xa5" * 65536)
        face = "40\nshot face\n"
        runs = {
            # Resources only, nothing saved yet: the first boot.
            "tight": _run(td, "tight", face + "relaunch\n40\nshot relaunch\n", TIGHT, fs_tight,
                          save=td / "fs-saved"),
            # The launcher opens with an animation and takes no keys until it
            # has finished, so wait 100 frames (2 s of emulated time).
            "roomy": _run(td, "roomy", face + "click select\n100\nshot launcher\n"
                          "click back\n60\nshot back\n100\nclick down\n100\nshot timeline\n",
                          ROOMY, fs_roomy),
            # The iPod's own buttons do nothing in PebbleOS.
            "hwkeys": _run(td, "hwkeys", face + "hw play\nhw volup\nhw voldown\nhw home\n100\n"
                           "shot after\n", TIGHT, _copy_data(td / "fs-hw")),
            "noflash": _run(td, "noflash", "4\nshot face\n", TIGHT, None),
            "short": _run(td, "short", "4\nshot face\n", TIGHT, fs_short),
            "badres": _run(td, "badres", face, TIGHT, fs_badres),
            "corrupt": _run(td, "corrupt", face, TIGHT, fs_corrupt),
            "lowmem": _run(td, "lowmem", "1\nshot face\n", None, None, largest=262144),
            # The Music app drives the iPod's player: Select, Down, Up.
            # Music is first in the menu while the iPod plays.
            "music": _run(td, "music", "300\nclick select\n100\nclick select\n200\nshot music\n"
                          "click select\n100\nclick down\n100\nclick up\n100\nclick select\n100\nshot music2\n",
                          ROOMY, _copy_data(td / "fs-music")),
            # Down through the menu to Timer, open it, take a minute off.
            "timer": _run(td, "timer", "300\nclick select\n100\n" + "click down\n60\n" * 11 +
                          "shot menu\nclick select\n120\nshot timer\nclick down\n60\nclick down\n60\nshot timer2\n",
                          TIGHT, _copy_data(td / "fs-timer")),
        }
        pbws = os.environ.get("PEBBLEOS_TEST_PBWS")
        if pbws:
            import shutil
            fs_apps = _copy_data(td / "fs-apps")
            (fs_apps / "apps").mkdir()
            for f in sorted(Path(pbws).glob("*.pbw")):
                shutil.copy2(f, fs_apps / "apps" / f.name)
            runs["apps"] = _run(td, "apps", "500\nshot face\n", TIGHT, fs_apps, save=td / "fs-apps-saved")
        cls.out = {}
        for name, proc in runs.items():
            cls.out[name] = proc.communicate()[0]
            cls.out[name + ".rc"] = proc.returncode
        if "apps" in runs:
            proc = _run(td, "apps2", "300\nshot face\n", ROOMY, td / "fs-apps-saved",
                        save=td / "fs-apps-saved2")
            cls.out["apps2"] = proc.communicate()[0]
            cls.out["apps2.rc"] = proc.returncode
        # Second boot from the file system the first boot left behind.
        proc = _run(td, "second", face, ROOMY, td / "fs-saved")
        cls.out["second"] = proc.communicate()[0]
        cls.out["second.rc"] = proc.returncode
        shots = os.environ.get("PEBBLEOS_SHOTS")
        if shots:
            import shutil
            for name in ("tight/face", "roomy/launcher", "noflash/face", "badres/face", "lowmem/face"):
                src = td / f"{name}.png"
                if src.is_file():
                    shutil.copy2(src, Path(shots) / (name.replace("/", "-") + ".png"))
        cls.td = td

    @classmethod
    def tearDownClass(cls):
        cls._td.cleanup()

    def kind(self, run, shot):
        path = self.td / run / f"{shot}.kind"
        self.assertTrue(path.is_file(), msg=self.out.get(run))
        from PIL import Image
        with Image.open(self.td / run / f"{shot}.png") as im:
            self.assertEqual(im.size, (240, 432))
        return path.read_text().strip()

    def test_tight_memory_boots_to_watchface(self):
        self.assertEqual(self.out["tight.rc"], 0, self.out["tight"])
        self.assertIn("largest 1,048,576", self.out["tight"])
        self.assertEqual(self.kind("tight", "face"), "watchface", self.out["tight"])

    def test_roomy_memory_boots_to_watchface(self):
        self.assertEqual(self.out["roomy.rc"], 0, self.out["roomy"])
        self.assertEqual(self.kind("roomy", "face"), "watchface", self.out["roomy"])

    def test_ipod_buttons_are_ignored(self):
        self.assertEqual(self.kind("hwkeys", "after"), "watchface", self.out["hwkeys"])

    def test_buttons_open_launcher_and_go_back(self):
        # Tapping the watch (Select) opens the launcher, BACK closes it.
        self.assertEqual(self.kind("roomy", "launcher"), "launcher", self.out["roomy"])
        self.assertEqual(self.kind("roomy", "back"), "watchface", self.out["roomy"])

    def test_down_area_opens_timeline(self):
        # DOWN below the watch opens the timeline ("no events"), as Down
        # does on a Pebble.
        self.kind("roomy", "timeline")
        self.assertNotEqual((self.td / "roomy" / "timeline.png").read_bytes(),
                            (self.td / "roomy" / "back.png").read_bytes())

    def test_relaunch_does_not_leak(self):
        # Opening the app again frees the old aux block before taking a new one.
        self.assertEqual(self.kind("tight", "relaunch"), "watchface", self.out["tight"])
        self.assertIn("OS heap: blocks held 1 ", self.out["tight"])
        self.assertIn("aux block: set", self.out["tight"])

    def test_no_save_first_boot_writes_little(self):
        import re
        m = re.search(r"data.fs: (\d+) files written \(([\d,]+) bytes\)", self.out["tight"])
        self.assertIsNotNone(m, self.out["tight"])
        # Formatting the file system, then the relaunch. Banks are written
        # once per frame at most, not once per kernel write.
        self.assertLess(int(m.group(2).replace(",", "")), 8 * 1024 * 1024)

    def test_second_boot_reads_saved_state(self):
        import re
        self.assertEqual(self.kind("second", "face"), "watchface", self.out["second"])
        m = re.search(r"data.fs: (\d+) files written", self.out["second"])
        written = int(m.group(1)) if m else 0
        self.assertLessEqual(written, 8, self.out["second"])

    def test_corrupt_save_still_boots(self):
        self.assertEqual(self.kind("corrupt", "face"), "watchface", self.out["corrupt"])

    def test_no_flash_files_shows_resources_screen(self):
        self.assertEqual(self.kind("noflash", "face"), "no-resources", self.out["noflash"])
        self.assertIn("blocks held 0", self.out["noflash"])

    def test_missing_resource_bank_shows_resources_screen(self):
        self.assertEqual(self.kind("short", "face"), "no-resources", self.out["short"])

    def test_corrupt_resources_stop_cleanly(self):
        # PebbleOS finds the CRC mismatch and asks to reset; the app shows
        # a plain screen instead of a frozen panel.
        self.assertIn(self.kind("badres", "face"), ("stopped",), self.out["badres"])

    def test_music_app_drives_the_ipod_player(self):
        out = self.out["music"]
        self.assertEqual(self.out["music.rc"], 0, out)
        # PebbleOS ignores keys while a window slides in, which takes up
        # to about 150 emulator frames (docs/PEBBLEOS.md), so the first
        # Select, 100 frames after Music opens, does nothing.
        self.assertIn("media calls: next prev pause", out)

    def test_timer_opens_and_counts(self):
        self.assertEqual(self.out["timer.rc"], 0, self.out["timer"])
        self.assertEqual(self.kind("timer", "menu"), "launcher", self.out["timer"])
        self.kind("timer", "timer")
        self.assertNotEqual((self.td / "timer" / "menu.png").read_bytes(),
                            (self.td / "timer" / "timer.png").read_bytes())
        self.assertNotEqual((self.td / "timer" / "timer.png").read_bytes(),
                            (self.td / "timer" / "timer2.png").read_bytes())

    @unittest.skipUnless(os.environ.get("PEBBLEOS_TEST_PBWS"),
                         "set PEBBLEOS_TEST_PBWS to a folder of .pbw files (not in the repo)")
    def test_pbws_install_at_tight_memory_then_skip(self):
        out = self.out["apps"]
        self.assertEqual(self.out["apps.rc"], 0, out)
        log = (self.td / "fs-apps-saved" / "apps-log.txt").read_text()
        n = len(list(Path(os.environ["PEBBLEOS_TEST_PBWS"]).glob("*.pbw")))
        self.assertEqual(log.count("installed "), n, log)
        self.assertIn("app memory: ", log)
        log2 = (self.td / "fs-apps-saved2" / "apps-log.txt").read_text()
        self.assertEqual(log2.count("already there"), n, log2)
        self.assertEqual(self.kind("apps2", "face"), "watchface", self.out["apps2"])

    def test_low_memory_screen(self):
        self.assertEqual(self.kind("lowmem", "face"), "low-memory", self.out["lowmem"])
        self.assertIn("blocks held 0", self.out["lowmem"])


if __name__ == "__main__":
    unittest.main()
