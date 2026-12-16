#!/usr/bin/env python3
"""Patch the TA image so chip_type 44 reports 35 columns (160x35) instead of
32: the sensor streams 160x35x12bit = 8400 bytes per frame, so a 32-column
view reads a misaligned slice of every row."""
import struct
import subprocess

TA = "/mnt/d/K50-Debian/refs/goodixfp.ta"
OUT = "/mnt/d/K50-Debian/out/goodixfp_ta_c35.ta"


def sections():
    out = subprocess.check_output(["aarch64-linux-gnu-readelf", "-S", "-W", TA], text=True)
    secs = []
    for line in out.splitlines():
        p = line.strip().replace("[", " ").replace("]", " ").split()
        if len(p) < 6:
            continue
        try:
            secs.append((int(p[3], 16), int(p[4], 16), int(p[5], 16)))
        except ValueError:
            continue
    return secs


def v2f(v):
    for addr, off, size in sections():
        if addr <= v < addr + size and addr:
            return off + (v - addr)
    raise SystemExit("unmapped 0x%x" % v)


# build the replacement instruction with the assembler
asm = ".text\n.global f\nf:\n movk x15, #0x23, lsl #32\n"
open("/tmp/mk.s", "w").write(asm)
subprocess.check_call(["aarch64-linux-gnu-as", "-o", "/tmp/mk.o", "/tmp/mk.s"])
obj = subprocess.check_output(["aarch64-linux-gnu-objcopy", "-O", "binary", "-j", ".text",
                               "/tmp/mk.o", "/dev/stdout"])
assert len(obj) >= 4, obj
new_insn = obj[:4]
print("new insn:", new_insn.hex())

data = bytearray(open(TA, "rb").read())
fo = v2f(0x4198FC)
old = bytes(data[fo:fo + 4])
print("old @0x4198fc:", old.hex(), "file off 0x%x" % fo)
if old == b"\x0f\x04\xc0\xf2":
    print("already patched?")
data[fo:fo + 4] = new_insn
open(OUT, "wb").write(data)
print("wrote", OUT)
