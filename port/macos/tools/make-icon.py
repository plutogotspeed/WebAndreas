#!/usr/bin/env python3
"""The macOS port's .app icon (docs/macos-port.md#the-app), drawn here so that no image is kept in the tree and none of
the game's is used: a rounded square with a sunset (a vertical gradient), a sun and a row of hills, written as an .icns
with PNG entries from 16 to 1024 pixels. Standard library only; deterministic, so the build reproduces it.

usage: make-icon.py OUT.icns
"""
import math
import struct
import sys
import zlib

# icns entry types holding PNG data, by size (16 and 32 also have their @2x twins: ic11-ic14)
ENTRIES = [("icp4", 16), ("icp5", 32), ("ic07", 128), ("ic08", 256), ("ic09", 512), ("ic10", 1024),
           ("ic11", 32), ("ic12", 64), ("ic13", 256), ("ic14", 512)]

TOP = (38, 20, 74)        # night violet
MIDDLE = (230, 82, 92)    # sunset pink
BOTTOM = (255, 176, 74)   # orange at the horizon
SUN = (255, 230, 150)
HILLS = (24, 14, 40)


def mix(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(3))


def pixel(x, y):
    """The colour at (x, y) in the unit square (y down), with alpha, before the edge's antialiasing."""
    sky = mix(TOP, MIDDLE, y / 0.6) if y < 0.6 else mix(MIDDLE, BOTTOM, (y - 0.6) / 0.4)
    colour = sky
    # the sun, low over the hills
    d = math.hypot(x - 0.5, y - 0.62)
    if d < 0.2:
        colour = SUN
    elif d < 0.23:
        colour = mix(SUN, sky, (d - 0.2) / 0.03)
    # hills: two sine ridges
    ridge = 0.72 + 0.04 * math.sin(x * 9.0 + 0.5) + 0.03 * math.sin(x * 23.0)
    if y > ridge:
        colour = HILLS
    return colour


def coverage(x, y, size):
    """How much of the pixel the rounded square (macOS's icon grid: 80% of the canvas, radius 18%) covers."""
    inset, radius = 0.1, 0.18 * 0.8
    lo, hi = inset + radius, 1 - inset - radius
    cx = min(max(x, lo), hi)
    cy = min(max(y, lo), hi)
    d = math.hypot(x - cx, y - cy) - radius
    return min(max(0.5 - d * size, 0.0), 1.0)


def png(size):
    rows = []
    for j in range(size):
        row = bytearray(b"\0")
        y = (j + 0.5) / size
        for i in range(size):
            x = (i + 0.5) / size
            a = coverage(x, y, size)
            if a <= 0:
                row += b"\0\0\0\0"
                continue
            # inside the square, the picture is drawn in its 80%
            r, g, b = pixel((x - 0.1) / 0.8, (y - 0.1) / 0.8)
            row += bytes((r, g, b, int(round(a * 255))))
        rows.append(bytes(row))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xffffffff)

    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) + chunk(b"IEND", b""))


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    images = {}
    body = b""
    for kind, size in ENTRIES:
        if size not in images:
            images[size] = png(size)
        body += kind.encode() + struct.pack(">I", 8 + len(images[size])) + images[size]
    with open(sys.argv[1], "wb") as f:
        f.write(b"icns" + struct.pack(">I", 8 + len(body)) + body)


if __name__ == "__main__":
    main()
