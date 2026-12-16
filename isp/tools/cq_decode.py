#!/usr/bin/env python3
"""Decode MTK camsys "Force Dump" CQ snapshots (logs/hyperos/dump_*.bin).

Dump layout (verified against cq_preview_*.txt, 2026-11-23)
----------------------------------------------------------
  0                : 232-byte ASCII/binary header ("Camsys Force Dump", seq=...)
  232              : CQ working buffer copy, 65536 bytes
                     [0 .. desc_size)        = descriptor table (1776 B = 148 descs)
                     [1776 .. 1932)          = sub-descriptor table (156 B = 13 descs)
                     rest                    = payload: value words + meta_in + cfg_par
  ...              : meta_in (114688 B) / frame_par / cfg_par

Descriptor = struct mtk_cq_desc { u32 ctrl; u64 values_iova; } __packed  (12 B)

  ctrl[15:0]  = CAM register offset bits [15:0]  (relative to 0x1a030000)
  ctrl[24:16] = value count - 1
  ctrl[26:25] = type: 0 = write values, 3 = END of table
  ctrl[31:27] = register offset bits [20:16]  (page; 3 = raw page, 5 = raw page + 0x20000)

  values_iova = IOVA of the value words; the words live inside the dumped CQ
                buffer when (values_iova - cq_iova) < 65536, otherwise in an
                external buffer that is NOT part of the dump ("out of range").

Usage
-----
  ./cq_decode.py table  logs/hyperos/dump_4475.bin          # full listing
  ./cq_decode.py diff   A.bin B.bin                          # block-level diff
  ./cq_decode.py truth  logs/hyperos/dump_4475.bin           # markdown truth table
  ./cq_decode.py names                                       # reg names from mtk_cam-regs.h
"""
import os
import re
import struct
import sys

HDR = 232
CQ_SZ = 65536
DESC_SZ = 12
NDESC = 148
NSUBDESC = 13
RAW_BASE = 0x1A030000
PAGE5_OFF = 0x20000

REGS_H = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..",
                      "out", "isp_port", "drivers", "media", "platform", "mtk-isp",
                      "camsys", "isp7_1", "cam", "mtk_cam-regs.h")


def load_names():
    """offset -> short register name, from mtk_cam-regs.h (+ a few known extras)."""
    names = {}
    try:
        src = open(REGS_H, encoding="utf-8", errors="replace").read()
    except OSError:
        src = ""
    for name, off in re.findall(r"#define\s+(REG_[A-Z0-9_]+?)\s+(0x[0-9A-Fa-f]+)\b", src):
        names.setdefault(int(off, 16), name.replace("REG_", "").replace("_BASE", ""))
    names.setdefault(0x0000, "CAM_CTL")
    names.setdefault(0x00A4, "CQ/IMGO credit")
    names.setdefault(0x0600, "?")
    names.setdefault(0x45D0, "AA/LSC coef DMA")
    return names


def decode(fn):
    """-> (cq_iova, [descriptors], [subdescs])"""
    data = open(fn, "rb").read()
    cq = data[HDR:HDR + CQ_SZ]
    descs = []
    for k in range(NDESC):
        ctrl, va = struct.unpack_from("<IQ", cq, k * DESC_SZ)
        pg = (ctrl >> 27) & 0x1F
        off = (ctrl & 0xFFFF) | (pg << 16)
        cnt = ((ctrl >> 16) & 0x1FF) + 1
        typ = (ctrl >> 25) & 3
        if typ == 3:
            break
        descs.append({"idx": k, "ctrl": ctrl, "off": off, "pg": pg,
                      "rel": (PAGE5_OFF + (off & 0xFFFF)) if pg == 5 else (off & 0xFFFF),
                      "cnt": cnt, "iova": va, "vals": None})
    subs = []
    for k in range(NSUBDESC):
        ctrl, va = struct.unpack_from("<IQ", cq, 1776 + k * DESC_SZ)
        pg = (ctrl >> 27) & 0x1F
        off = (ctrl & 0xFFFF) | (pg << 16)
        cnt = ((ctrl >> 16) & 0x1FF) + 1
        typ = (ctrl >> 25) & 3
        if typ == 3:
            break
        subs.append({"idx": k, "ctrl": ctrl, "off": off, "pg": pg, "cnt": cnt, "iova": va})
    # cq_iova comes straight from the dump header (offset 112, u64)
    try:
        (cq_iova,) = struct.unpack_from("<Q", data, 64 + 8 + 8 + 32)
    except struct.error:
        cq_iova = 0
    for d in descs:
        o = d["iova"] - cq_iova
        if d["iova"] and 0 <= o and o + d["cnt"] * 4 <= CQ_SZ:
            d["vals"] = list(struct.unpack_from("<%dI" % d["cnt"], cq, o))
    return cq_iova, descs, subs


def by_block(descs):
    out = {}
    for d in descs:
        out[d["rel"]] = d
    return out


def cmd_table(fn):
    names = load_names()
    cq_iova, descs, subs = decode(fn)
    print("# %s  cq_iova=0x%x  %d descs (+%d sub)" % (fn, cq_iova, len(descs), len(subs)))
    for d in descs:
        vals = " ".join("%08x" % v for v in d["vals"]) if d["vals"] else \
            "<external @0x%x>" % d["iova"]
        print("[%3d] p%d %05x %-18s cnt=%3d %s" %
              (d["idx"], d["pg"], d["rel"], names.get(d["rel"], "?"), d["cnt"], vals))
    for s in subs:
        print("[sub %2d] p%d %05x cnt=%3d iova=0x%x" %
              (s["idx"], s["pg"], s["off"], s["cnt"], s["iova"]))


def cmd_diff(fa, fb):
    _, da, _ = decode(fa)
    _, db, _ = decode(fb)
    a, b = by_block(da), by_block(db)
    onlya = sorted(set(a) - set(b))
    onlyb = sorted(set(b) - set(a))
    print("== only in %s (%d)" % (os.path.basename(fa), len(onlya)))
    for o in onlya:
        print("  %05x cnt=%d" % (o, a[o]["cnt"]))
    print("== only in %s (%d)" % (os.path.basename(fb), len(onlyb)))
    for o in onlyb:
        print("  %05x cnt=%d" % (o, b[o]["cnt"]))
    print("== differing values")
    for o in sorted(set(a) & set(b)):
        va, vb = a[o]["vals"], b[o]["vals"]
        if va is None or vb is None:
            if (va is None) != (vb is None):
                print("  %05x pointer/env differs" % o)
            continue
        if va != vb:
            for i, (x, y) in enumerate(zip(va, vb)):
                if x != y:
                    print("  %05x w%-2d  %08x -> %08x" % (o, i, x, y))


def cmd_names():
    for off, name in sorted(load_names().items()):
        print("%05x %s" % (off, name))


def cmd_truth(steady_fn):
    """Markdown: every vendor steady-state block, static vs per-frame dynamic."""
    names = load_names()
    _, steady, _ = decode(steady_fn)
    # dynamic set = blocks whose words change between the 3 consecutive dumps
    dyn = set()
    seq = [f for f in ("dump_4473.bin", "dump_4474.bin", "dump_4475.bin")
           if os.path.exists(os.path.join(os.path.dirname(steady_fn), f))]
    if len(seq) >= 2:
        blks = []
        for f in seq:
            _, ds, _ = decode(os.path.join(os.path.dirname(steady_fn), f))
            blks.append(by_block(ds))
        for o in blks[0]:
            if all(o in b for b in blks):
                vals = [b[o]["vals"] for b in blks]
                if all(v is not None for v in vals) and any(v != vals[0] for v in vals):
                    dyn.add(o)
    print("| rel | page | name | words | class | word0 (steady) |")
    print("|---|---|---|---|---|---|")
    for d in sorted(steady, key=lambda x: x["rel"]):
        cls = "**per-frame**" if d["rel"] in dyn else "static"
        w0 = "%08x" % d["vals"][0] if d["vals"] else "ext"
        print("| %05x | p%d | %s | %d | %s | %s |" %
              (d["rel"], d["pg"], names.get(d["rel"], "?"), d["cnt"], cls, w0))
    print("\nper-frame dynamic words: %d blocks" % len(dyn))
    for o in sorted(dyn):
        print("- %05x %s" % (o, names.get(o, "?")))


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    cmd = sys.argv[1]
    if cmd == "table" and len(sys.argv) > 2:
        cmd_table(sys.argv[2])
    elif cmd == "diff" and len(sys.argv) > 3:
        cmd_diff(sys.argv[2], sys.argv[3])
    elif cmd == "names":
        cmd_names()
    elif cmd == "truth" and len(sys.argv) > 2:
        cmd_truth(sys.argv[2])
    else:
        print(__doc__)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
