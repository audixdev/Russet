#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes a small stand-in for an IPSW: a zip64 archive with a deflated and a stored member, and one more."""
import random, sys, zipfile

r = random.Random(1)
with zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_STORED, allowZip64=True) as z:
    def add(name, data, how):
        info = zipfile.ZipInfo(name)
        info.compress_type = how
        with z.open(info, "w", force_zip64=True) as f: f.write(data)
        i = z.getinfo(name)
        print(name, i.compress_size, i.file_size)
    add("Firmware/tree.im4p", b"device tree " * 5000, zipfile.ZIP_DEFLATED)
    add("other.bin", bytes(1000), zipfile.ZIP_STORED)
    add("system.dmg.aea", r.randbytes(3_000_000), zipfile.ZIP_STORED)
