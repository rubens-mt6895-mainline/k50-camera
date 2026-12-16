#!/usr/bin/env python3
"""Decode the chip_type jump table at 0x761dd0 in the TA and find the target
block for chip_type 44, then print the 8-byte geometry constant it stores."""
import struct
import subprocess
import sys

TA = "/mnt/d/K50-Debian/refs/goodixfp.ta"

# map vaddr -> file offset using readelf sections
out = subprocess.check_output(["aarch64-linux-gnu-readelf", "-S", "-W", TA], text=True)
sections = []
for line in out.splitlines():
    line = line.strip()
    if not line.startswith("["):
        continue
    parts = line.replace("[", " ").replace("]", " ").split()
    # parts: idx name type addr off size ...
    if len(parts) < 6:
        continue
    try:
        name = parts[1]
        addr = int(parts[3], 16)
        off = int(parts[4], 16)
        size = int(parts[5], 16)
    except ValueError:
        continue
    sections.append((name, addr, off, size))

def v2f(vaddr):
    for name, addr, off, size in sections:
        if addr <= vaddr < addr + size and addr != 0:
            return off + (vaddr - addr)
    raise SystemExit("no section for 0x%x" % vaddr)

with open(TA, "rb") as f:
    data = f.read()

tbl_v = 0x761dd0
base = 0x418bd4
for idx in (0x2c, 44, 0x2b):
    fo = v2f(tbl_v + idx * 2)
    rel = struct.unpack_from("<h", data, fo)[0]
    print("chip_type %#x -> target %#x" % (idx, base + rel))

# dump the target block for 44
fo = v2f(tbl_v + 44 * 2)
rel = struct.unpack_from("<h", data, fo)[0]
tgt = base + rel
print("block for 44 = 0x%x" % tgt)
start = v2f(tgt)
chunk = data[start:start + 160]
print(chunk.hex())
