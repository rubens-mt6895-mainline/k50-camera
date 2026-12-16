#!/usr/bin/env python3
"""Dump ELF symbol names (dynsym + symtab) from an Android/HyperOS .so.

usage: elf_syms.py <file.so> [substring-filter]
Handles ELF32/ELF64, little/big endian.  Used to find the hardware-abstraction
layer's register/IRQ helpers (gf_hw_*, *_reg*, *_irq*) inside the vendor
Goodix libraries, so the real finger-event source can be identified.
"""
import struct
import sys

path = sys.argv[1]
filt = sys.argv[2] if len(sys.argv) > 2 else ""
d = open(path, "rb").read()
assert d[:4] == b"\x7fELF", "not an ELF"
is64 = d[4] == 2
e = "<" if d[5] == 1 else ">"
if is64:
    shoff = struct.unpack_from(e + "Q", d, 0x28)[0]
    shentsize = struct.unpack_from(e + "H", d, 0x3A)[0]
    shnum = struct.unpack_from(e + "H", d, 0x3C)[0]
    shstrndx = struct.unpack_from(e + "H", d, 0x3E)[0]
else:
    shoff = struct.unpack_from(e + "I", d, 0x20)[0]
    shentsize = struct.unpack_from(e + "H", d, 0x2E)[0]
    shnum = struct.unpack_from(e + "H", d, 0x30)[0]
    shstrndx = struct.unpack_from(e + "H", d, 0x32)[0]

secs = []
for i in range(shnum):
    o = shoff + i * shentsize
    if is64:
        f = struct.unpack_from(e + "IIQQQQIIQQ", d, o)
    else:
        f = struct.unpack_from(e + "IIIIIIIIII", d, o)
    secs.append(dict(name=f[0], type=f[1], off=f[4], size=f[5], link=f[6], ent=f[9]))

shstr_off = secs[shstrndx]["off"]


def sname(n):
    s = shstr_off + n
    return d[s:d.index(b"\0", s)].decode("latin1")


print("sections:", ", ".join(sname(s["name"]) for s in secs if s["type"] in (2, 11)))
total = 0
for s in secs:
    if s["type"] not in (2, 11):
        continue
    strtab = secs[s["link"]]["off"]
    n = s["size"] // s["ent"] if s["ent"] else 0
    print("--- %s: %d symbols" % (sname(s["name"]), n))
    for k in range(n):
        o = s["off"] + k * s["ent"]
        try:
            if is64:
                st_name, st_info, st_other, st_shndx, st_value, st_size = \
                    struct.unpack_from(e + "IBBHQQ", d, o)
            else:
                st_name, st_value, st_size, st_info, st_other, st_shndx = \
                    struct.unpack_from(e + "IIIBBH", d, o)
        except struct.error:
            break
        nm = d[strtab + st_name:d.index(b"\0", strtab + st_name)].decode("latin1")
        if not nm:
            continue
        total += 1
        if filt and filt.lower() not in nm.lower():
            continue
        print("  %#x %6d %s" % (st_value, st_size, nm))
print("total symbols:", total)
