#!/usr/bin/env python3
"""Decode chip_type switch (offsets are s16 << 2) and dump the block for 44."""
import struct
import subprocess

TA = "/mnt/d/K50-Debian/refs/goodixfp.ta"
out = subprocess.check_output(["aarch64-linux-gnu-readelf", "-S", "-W", TA], text=True)
sections = []
for line in out.splitlines():
    parts = line.strip().replace("[", " ").replace("]", " ").split()
    if len(parts) < 6:
        continue
    try:
        addr = int(parts[3], 16); off = int(parts[4], 16); size = int(parts[5], 16)
    except ValueError:
        continue
    sections.append((addr, off, size))

def v2f(v):
    for addr, off, size in sections:
        if addr <= v < addr + size and addr:
            return off + (v - addr)
    raise SystemExit("unmapped 0x%x" % v)

data = open(TA, "rb").read()
tbl = 0x761dd0
base = 0x418bd4
fo = v2f(tbl + 44 * 2)
rel = struct.unpack_from("<h", data, fo)[0]
tgt = base + (rel << 2)
print("44 -> 0x%x" % tgt)
d = subprocess.check_output(["aarch64-linux-gnu-objdump", "-d",
                             "--start-address=0x%x" % tgt,
                             "--stop-address=0x%x" % (tgt + 96), TA], text=True)
print(d)
