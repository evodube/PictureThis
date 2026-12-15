#!/usr/bin/env python3
"""Writes the 1000 placeholder textures (Textures/PictureThis/slot000.dds ...) into a folder.

    python tools/make_slots.py <folder>

Each is its own little 4x8 texture, so the game makes its own texture object for each; the plugin puts the pictures in
those (as Real Videos does with its screens). 4x8 is how it knows one for certain.
"""
import os
import struct
import sys

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
head = b"DDS " + struct.pack("<31I", 124, 0x100F, 8, 4, 16, 0, 1, *[0] * 11, 32, 0x41, 0, 32, 0xFF0000, 0xFF00, 0xFF,
                             0xFF000000, 0x1000, 0, 0, 0, 0)
assert len(head) == 128
for i in range(1000):
    with open(os.path.join(out, f"slot{i:03}.dds"), "wb") as f:
        f.write(head + bytes([200, 218, 226, 255]) * 32)  # (plain canvas)
