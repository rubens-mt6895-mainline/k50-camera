#!/usr/bin/env python3
"""Recover the Goodix trustlet's command-id -> name mapping from its ELF relocations.

A TEE TA is position independent, so `static const char *cmd_names[]` lives in a
relocated array: in the file the slots are zero and the real addresses sit in the
relocation table as addends.  Each name string (found with `strings -t x`) thus
appears as an addend at some slot; the slot index is the array index, which is
how the TA numbers its commands.

Cross-check anchors measured earlier: 1021 CAMERA_CAPTURE, 1098 TEST_POLLING_IMAGE.
"""
import struct
import sys

PATH = sys.argv[1] if len(sys.argv) > 1 else "/opt/goodixta/ta/goodixfp.ta"
data = open(PATH, "rb").read()

# ---- minimal ELF64 parser -------------------------------------------------
assert data[:4] == b"\x7fELF", "not an ELF"
e_shoff = struct.unpack_from("<Q", data, 0x28)[0]
e_shentsize = struct.unpack_from("<H", data, 0x3A)[0]
e_shnum = struct.unpack_from("<H", data, 0x3C)[0]
e_shstrndx = struct.unpack_from("<H", data, 0x3E)[0]

sections = []
for i in range(e_shnum):
    off = e_shoff + i * e_shentsize
    name, typ, flags, addr, offset, size, link, info, align, entsize = \
        struct.unpack_from("<IIQQQQIIQQ", data, off)
    sections.append(dict(i=i, name_off=name, type=typ, addr=addr, offset=offset,
                         size=size, entsize=entsize))

shstr = sections[e_shstrndx]


def sec_name(sec):
    start = shstr["offset"] + sec["name_off"]
    end = data.index(b"\x00", start)
    return data[start:end].decode("latin1")


for s in sections:
    s["name"] = sec_name(s)

# ---- collect relocation addends -------------------------------------------
rela = [s for s in sections if s["type"] == 4]  # SHT_RELA
print(f"rela sections: {[(s['name'], s['size'] // 24) for s in rela]}")

want = {}          # addend -> list of (section, r_offset)
interesting = set()
for s in sections:
    if s["type"] not in (1, 8):   # PROGBITS / NOBITS
        continue
    text = data[s["offset"]:s["offset"] + s["size"]]
    for m in range(len(text) - 9):
        if text[m:m + 9].startswith(b"GF_CMD_"):
            pass
    # record name string addresses (vaddr == file offset in this TA)
    idx = 0
    while True:
        i = text.find(b"GF_CMD_", idx)
        if i < 0:
            break
        end = text.index(b"\x00", i)
        interesting.add(s["addr"] + i)
        idx = i + 1

print(f"GF_CMD_* names found in loadable sections: {len(interesting)}")

hits = {}   # addend -> (rela section name, r_offset, index)
for s in rela:
    n = s["size"] // 24
    for k in range(n):
        r_offset, r_info, r_addend = struct.unpack_from("<QQq", data, s["offset"] + k * 24)
        if r_addend in interesting:
            hits.setdefault(r_addend, []).append((s["name"], r_offset, k))

print(f"addends matching a GF_CMD_* name: {len(hits)}")
for addend in sorted(hits):
    name = data[addend:data.index(b"\x00", addend)].decode("latin1")
    print(f"  {name:52s} addend={hex(addend)} slots={[(h[0], hex(h[1])) for h in hits[addend]]}")

# ---- infer the array -------------------------------------------------------
offs = sorted({h[1] for lst in hits.values() for h in lst})
if offs:
    base = offs[0]
    print(f"\narray base {hex(base)}  slots {len(offs)}  span {(offs[-1] - base) // 8 + 1}")
    print("inferred ids (slot index + 1000):")
    for slot in offs:
        idx = (slot - base) // 8
        for addend in hits:
            for r in hits[addend]:
                if r[1] == slot:
                    nm = data[addend:data.index(b"\x00", addend)].decode("latin1")
                    print(f"  idx={idx:3d} id={1000 + idx:4d}  {nm}")
