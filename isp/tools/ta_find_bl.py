#!/usr/bin/env python3
"""Find every AArch64 BL whose target == given vaddr inside the Goodix TA ELF.

Usage: python3 tools/ta_find_bl.py <ta-file> <target-vaddr-hex> [--patch]

Mapping convention (matches our host patches): file_offset == vaddr - 0x400000,
verified against known patched sites (e.g. 0x450248 -> TA_BASE+0x50248).
"""
import struct
import sys

BASE = 0x400000


def main():
    path = sys.argv[1]
    target = int(sys.argv[2], 16)
    patch = "--patch" in sys.argv[3:]

    data = bytearray(open(path, "rb").read())
    hits = []
    for off in range(0, len(data) - 4, 4):
        w = struct.unpack_from("<I", data, off)[0]
        if (w & 0xFC000000) != 0x94000000:
            continue
        imm = w & 0x03FFFFFF
        if imm & 0x02000000:
            imm -= 0x04000000
        pc = off + BASE
        if pc + (imm << 2) == target:
            hits.append((off, pc, w))

    print(f"file={path} size={len(data)} target=0x{target:08x} hits={len(hits)}")
    for off, pc, w in hits:
        print(f"  vaddr=0x{pc:08x} file_off=0x{off:06x} ta_base_off=0x{off:06x} insn=0x{w:08x}")
    if patch and hits:
        for off, pc, w in hits:
            struct.pack_into("<I", data, off, 0x52800000)  # mov w0, #0
        open(path, "wb").write(data)
        print("patched: all hits -> mov w0,#0 (0x52800000)")


if __name__ == "__main__":
    main()
