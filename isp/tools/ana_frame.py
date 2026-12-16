#!/usr/bin/env python3
"""Analyse a captured goodix 'frame' blob: infer geometry, histogram, and
render a PNG so the structure is visible."""
import sys, os

p = sys.argv[1]
d = open(p, "rb").read()
print("file:", p, "size:", len(d))
rows = 160
for hdr in (4, 5, 0):
    body = len(d) - hdr
    for bits in (12, 10, 8, 16):
        px = body * 8 // bits
        if px % rows == 0:
            print(f"  hdr={hdr} bits={bits} -> {rows} rows x {px // rows} cols")
print("first16:", d[:16].hex(" "))
print("last8:", d[-8:].hex(" "))
# treat as 12-bit little-endian pairs after 4-byte header
body = d[4:]
vals = []
for i in range(0, len(body) - 1, 3):
    a, b, c = body[i], body[i + 1], body[i + 2]
    vals.append(a | ((b & 0x0F) << 8))
    vals.append((b >> 4) | (c << 4))
print("12bit samples:", len(vals), "min", min(vals), "max", max(vals),
      "mean", round(sum(vals) / len(vals), 1))
# also plain 8-bit
b8 = d[4:]
print("8bit: min", min(b8), "max", max(b8), "mean", round(sum(b8) / len(b8), 1))
# rows of 8-bit: guess 35 cols
for cols in (32, 35, 40, 41, 64):
    if len(b8) >= rows * cols:
        s = sum(b8[:rows * cols]) / (rows * cols)
        print(f"  as 8bit {rows}x{cols}: mean {s:.1f}")
