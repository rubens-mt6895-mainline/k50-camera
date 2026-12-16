#!/usr/bin/env python3
"""Unpack the 12-bit frame and show per-column / per-row statistics so we can
tell real pixels from dummy columns."""
import sys
import os

def unpack12(buf, n):
    out = []
    i = 0
    while len(out) < n and i + 2 < len(buf):
        b0, b1, b2 = buf[i], buf[i + 1], buf[i + 2]
        out.append(b0 | ((b1 & 0x0f) << 8))
        out.append((b1 >> 4) | (b2 << 4))
        i += 3
    return out

path = sys.argv[1]
with open(path, "rb") as f:
    data = f.read()
print("file", path, "len", len(data), "head", data[:8].hex())
body = data[4:]
for cols in (35, 32):
    n = 160 * cols
    px = unpack12(body, n)
    if len(px) < n:
        print("cols", cols, "not enough pixels")
        continue
    print("=== assume 160 rows x %d cols ===" % cols)
    # per-column mean
    cmeans = []
    for c in range(cols):
        s = 0
        for r in range(160):
            s += px[r * cols + c]
        cmeans.append(s / 160.0)
    print("col means:", " ".join("%.0f" % m for m in cmeans))
    print("first col %.0f last col %.0f min %.0f max %.0f" % (cmeans[0], cmeans[-1], min(cmeans), max(cmeans)))
