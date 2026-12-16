#!/usr/bin/env python3
"""Find the (cmd id, name pointer) pairs in the Goodix trustlet's command table.

The TA keeps a name table in .rodata (GF_CMD_* strings, contiguous).  Each name
string is referenced from a struct; scanning for the 8-byte little-endian
pointer tells us what sits next to it, which is where the numeric command id
lives.
"""
import struct
import sys

PATH = sys.argv[1] if len(sys.argv) > 1 else "/opt/goodixta/ta/goodixfp.ta"
data = open(PATH, "rb").read()

# name -> virtual address in .rodata, taken from `strings -t x`
NAMES = {
    "TEST_INTERRUPT_PIN": 0x35C8A8,
    "TEST_CHECK_FINGER_EVENT": 0x35CA00,
    "FDT_DOWN_TIMEOUT": 0x35CB60,
    "CHECK_FINGER_LONG_PRESS": 0x35CB40,
    "TEST_POLLING_IMAGE": 0x35CDE8,
    "IRQ": 0x35C450,
    "SCREEN_OFF": 0x35C478,
    "CAMERA_CAPTURE": 0x35C4C0,
    "DETECT_SENSOR": 0x35C300,
}

# The ELF is loaded at 0x100000 already?  Find the file offset of .rodata by
# matching the raw "GF_CMD_DETECT_SENSOR" bytes and comparing to its vaddr.
probe = b"GF_CMD_DETECT_SENSOR\x00"
off = data.find(probe)
bias = off - 0x35C300 if off >= 0 else None
print(f"file={PATH} size={len(data)} rodata_file_off={hex(off) if off >= 0 else None} bias={hex(bias) if bias is not None else None}")

for name, vaddr in NAMES.items():
    faddr = vaddr + bias if bias is not None else vaddr
    pat = struct.pack("<Q", faddr)
    hits = []
    idx = 0
    while True:
        i = data.find(pat, idx)
        if i < 0:
            break
        hits.append(i)
        idx = i + 1
    print(f"\n== {name} vaddr={hex(vaddr)} hits={[hex(h) for h in hits[:8]]}")
    for h in hits[:4]:
        lo = max(0, h - 24)
        chunk = data[lo:h + 32]
        words = struct.unpack(f"<{(len(chunk) // 8) * 2}I", chunk[: (len(chunk) // 8) * 8])
        print(f"   @{hex(h)} words={[hex(w) for w in words]}")
        # any plausible command id (1000..1100) within +/- 24 bytes?
        for j in range(0, len(chunk) - 4):
            v = struct.unpack_from("<I", chunk, j)[0]
            if 990 <= v <= 1110:
                print(f"      candidate id {v} at @{hex(lo + j)}")
