#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 nano7kit contributors
# SPDX-License-Identifier: MIT
"""Make a small copy of a .pbw with only what the nano 7G build can use.

PebbleOS on the nano reads a .pbw whole into memory, and the iPod has
little of it to spare. A .pbw also carries the phone half of the app
(pebble-js-app.js and its map) and builds for round watches, which the
nano never uses. This keeps appinfo.json and the rectangular platform
folder PebbleOS would take the app from (emery first, then the rect
flexible builds, basalt, flint, diorite, aplite, the 2.x root).

With --stored the parts are stored, not compressed: the file then has the
same bytes on every computer (deflate output can differ between zlib
versions), so a kit can check it by its SHA-256 (get-pebble-apps.sh).

Usage: slim_pbw.py [--stored] IN.pbw OUT.pbw
"""
from __future__ import annotations

import sys
import zipfile

# PebbleOS on the nano (emery) takes the app from the first of these that
# has a pebble-app.bin, as subsys/samsa/samsa_pbw.c does; "rect-" stands
# for the flexible builds of the rectangular class, "" for the 2.x root.
ORDER = ("emery/", "rect-", "basalt/", "flint/", "diorite/", "aplite/", "")
KEEP_ROOT = ("appinfo.json", "manifest.json")


def chosen(names: list[str]) -> str | None:
    for d in ORDER:
        if d == "rect-":
            if any(n.startswith("rect-") and n.endswith("/pebble-app.bin") for n in names):
                return d
        elif d + "pebble-app.bin" in names:
            return d
    return None


def keep(name: str, d: str) -> bool:
    if name.endswith("/"):
        return False
    if "/" not in name:
        if name in KEEP_ROOT:
            return True
        return d == "" and (name in ("pebble-app.bin", "pebble-worker.bin") or name.startswith("app_resources"))
    return d != "" and name.startswith(d)


def slim(src: str, dst: str, stored: bool = False) -> tuple[int, int]:
    with zipfile.ZipFile(src) as zin:
        names = [i.filename for i in zin.infolist()]
        d = chosen(names)
        if d is None:
            raise ValueError("no app for a rectangular Pebble in this .pbw")
        infos = [i for i in zin.infolist() if keep(i.filename, d)]
        with zipfile.ZipFile(dst, "w") as zout:
            for info in infos:
                data = zin.read(info)
                zi = zipfile.ZipInfo(info.filename, date_time=info.date_time)
                zi.compress_type = zipfile.ZIP_STORED if stored else zipfile.ZIP_DEFLATED
                zi.external_attr = 0o644 << 16
                zout.writestr(zi, data)
    import os
    return os.path.getsize(src), os.path.getsize(dst)


def main(argv: list[str]) -> int:
    stored = "--stored" in argv
    argv = [a for a in argv if a != "--stored"]
    if len(argv) != 3:
        print(__doc__.strip().splitlines()[-1])
        return 2
    try:
        a, b = slim(argv[1], argv[2], stored)
    except (zipfile.BadZipFile, ValueError, OSError) as e:
        print(f"{argv[1]}: {e}")
        return 1
    print(f"{argv[1]}: {a} -> {b} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
