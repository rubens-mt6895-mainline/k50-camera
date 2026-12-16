#!/usr/bin/env python3
"""Offline verifier for the "replay the vendor MAIN CQ table" strategy.

Nothing here touches a device: it only compares files that were captured from
the stock HyperOS camera driver (logs/hyperos/**) with what our out-of-tree
driver would emit (out/isp_port/**).

Sub-commands
------------
  check [dump.bin ...]  template vs real dumps, block by block.
  classify              bucket every register block into CONST / FRAME /
                        SCENE by comparing 9 dumps; writes a markdown table.
  header                template vs the generated driver header
                        (mtk_cam-raw-vendor-cq-tbl.h) so a stale build cannot
                        silently ship.
  tbl                   logs/hyperos/tables/tbl_*.bin payload files vs template
                        words (catches truncation / byte-order damage).

Facts encoded here (all re-derived from the dumps, see
docs/VENDOR_CQ_TRUTH_20261123.md):

  * a CQ buffer holds a MAIN descriptor table (147 entries when steady) plus a
    separate SUB descriptor table (12 entries at offset 1776) for the hardware
    SCQ thread;
  * ctrl[31:27] is the page: 3 = raw page (0x1a030000), 5 = raw page + 0x20000
    (the CAM_YUV twin);
  * 0x4968/0x4980/0x4994/0x4880/0x49e0/0x4b40/0x4bf0/0x4ca0/0x4ce0/0x4d20
    carry DMA targets or frame sequence and must come from the driver, not
    from a static table.
"""
import glob
import os
import re
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cq_decode as D

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
HYPEROS = os.path.join(ROOT, "logs", "hyperos")
TEMPLATE = os.path.join(HYPEROS, "tables", "cq_template.txt")
TABLES = os.path.join(HYPEROS, "tables")
HEADER = os.path.join(ROOT, "out", "isp_port", "drivers", "media", "platform",
                      "mtk-isp", "camsys", "isp7_1", "cam",
                      "mtk_cam-raw-vendor-cq-tbl.h")

# Blocks whose *first word* is a DMA base / pointer / frame sequence, i.e. it
# is rewritten every frame by the driver and must never come from a static
# table.  Both the page-3 and the page-5 twin are listed by offset, so the
# check applies to (pg, off) pairs whose off is in here.
DRIVER_OWNED = {0x4980, 0x4994, 0x4968, 0x45d0, 0x4de0,
                0x4880, 0x49e0, 0x4b40, 0x4bf0, 0x4ca0, 0x4ce0, 0x4d20,
                0x4200, 0x42b0, 0x44c0, 0x4570, 0x4780, 0x47c0, 0x48c0,
                0x4900, 0x4a40, 0x4bc0}

# Blocks deliberately left out of the generated driver header (the driver
# programs its own DMA/scratch IOVA and its own frame sequence instead).
HDR_EXCL = {0x4980, 0x4994, 0x4880, 0x49e0, 0x4b40, 0x4bf0, 0x4ca0, 0x4ce0,
            0x4d20}

# 12 SUB-table blocks (both pages).
SUB_BLOCKS = {(3, 0x4968), (3, 0x4980), (3, 0x4994), (3, 0x00a4), (5, 0x00a4),
              (3, 0x00cc), (3, 0x0000), (5, 0x0000), (3, 0x0060), (5, 0x0060),
              (3, 0x06c4), (3, 0x06d4)}

STEADY = ["dump_4473.bin", "dump_4474.bin", "dump_4475.bin"]
OTHER = ["dump_first_1.bin", "dump_first_2.bin", "dump_first_8.bin",
         "dump_vfirst_1.bin", "dump_video_730.bin", "dump_video_735.bin"]


# --------------------------------------------------------------------------- #
def parse_template(fn=TEMPLATE):
    """-> list of {pg, off, cnt, vals} in file order."""
    out = []
    for line in open(fn, encoding="utf-8", errors="replace"):
        m = re.match(r"\s*(\d+)\s+p([35])\s+([0-9a-fA-F]+)\s+cnt=\s*(\d+)\s+"
                     r"val=0x[0-9a-fA-F]+\s*:\s*(.*)$", line)
        if not m:
            continue
        pg, off, cnt = int(m.group(2)), int(m.group(3), 16), int(m.group(4))
        vals = [int(w, 16) for w in m.group(5).split()][:cnt]
        if len(vals) != cnt:
            print("WARN 0x%05x: parsed %d of %d words" % (off, len(vals), cnt))
        out.append({"pg": pg, "off": off, "cnt": cnt, "vals": vals})
    return out


def split_template(tpl):
    main = [b for b in tpl if (b["pg"], b["off"]) not in SUB_BLOCKS]
    sub = [b for b in tpl if (b["pg"], b["off"]) in SUB_BLOCKS]
    return main, sub


def main_map(descs):
    """(pg, off16) -> descriptor, MAIN table only."""
    m = {}
    for d in descs:
        if d["pg"] not in (3, 5):
            continue
        m[(d["pg"], d["off"] & 0xFFFF)] = d
    return m


def dump_main(fn):
    iova, descs, subs = D.decode(fn)
    return main_map(descs)


# --------------------------------------------------------------------------- #
def cmd_check(files):
    tpl_main, tpl_sub = split_template(parse_template())
    print("template: MAIN %d blocks / %d words, SUB %d blocks / %d words"
          % (len(tpl_main), sum(b["cnt"] for b in tpl_main),
             len(tpl_sub), sum(b["cnt"] for b in tpl_sub)))
    if not files:
        files = [os.path.join(HYPEROS, f) for f in STEADY + OTHER
                 if os.path.exists(os.path.join(HYPEROS, f))]
    for fn in files:
        db = dump_main(fn)
        miss, cnt_bad, mism, dyn, ext = [], [], [], 0, 0
        for b in tpl_main:
            k = (b["pg"], b["off"])
            d = db.get(k)
            if d is None:
                miss.append(b["off"])
                continue
            if d["cnt"] != b["cnt"]:
                cnt_bad.append((b["off"], d["cnt"], b["cnt"]))
                continue
            if d["vals"] is None:
                ext += 1
                continue
            bad = [(i, tv, dv) for i, (tv, dv) in enumerate(zip(b["vals"], d["vals"]))
                   if tv != dv]
            if not bad:
                continue
            if b["off"] in DRIVER_OWNED and all(i == 0 for i, _, _ in bad):
                dyn += 1
            else:
                mism.append((b["off"], bad[:3], len(bad)))
        extra = [k for k in db if k not in {(b["pg"], b["off"]) for b in tpl_main}]
        print("%-20s MAINDESC=%3d  match=%3d  dyn-only=%2d  external=%d  "
              "missing=%d  extra=%d  MISMATCH=%d  cnt_bad=%d"
              % (os.path.basename(fn), len(db),
                 len(tpl_main) - len(miss) - len(mism) - len(cnt_bad) - dyn - ext,
                 dyn, ext, len(miss), len(extra), len(mism), len(cnt_bad)))
        if miss:
            print("    missing:", " ".join("%x" % m for m in miss))
        if extra:
            print("    extra:", " ".join("%x/%d" % k for k in extra))
        for off, bad, n in mism:
            print("    mismatch %05x: %d word(s) e.g. %s"
                  % (off, n, ", ".join("[%d] tpl=%08x dump=%08x" % b for b in bad)))
        for off, dc, tc in cnt_bad:
            print("    count %05x: dump=%d tpl=%d" % (off, dc, tc))


# --------------------------------------------------------------------------- #
def cmd_classify(out_md=None):
    """Bucket every template block by how its values move.

    PREVIEW = 4473/4474/4475 + first_1/2/8 (same 4000x3000 preview stream)
    VIDEO   = vfirst_1/730/735 (video stream, different resolution)
    """
    prev = ["dump_4473.bin", "dump_4474.bin", "dump_4475.bin",
            "dump_first_1.bin", "dump_first_2.bin", "dump_first_8.bin"]
    vid = ["dump_vfirst_1.bin", "dump_video_730.bin", "dump_video_735.bin"]
    snaps = {}
    for n in prev + vid:
        p = os.path.join(HYPEROS, n)
        if os.path.exists(p):
            snaps[n] = dump_main(p)
    rows = []
    for b in split_template(parse_template())[0]:
        k = (b["pg"], b["off"])
        def get(n):
            d = snaps.get(n, {}).get(k)
            return d["vals"] if d and d["vals"] is not None else None
        pv = [get(n) for n in prev if n in snaps]
        vd = [get(n) for n in vid if n in snaps]
        if all(v is None for v in pv + vd):
            cls = "external-buffer"
        elif any(v is None for v in pv):
            cls = "block-absent-in-some-preview-frame"
        elif len(set(map(tuple, pv))) > 1:
            cls = "preview-VARIES"
        elif vd and all(v is not None for v in vd) and set(map(tuple, vd)) != {tuple(pv[0])}:
            cls = "preview-CONST / video-differs"
        else:
            cls = "CONST"
        rows.append((b["pg"], b["off"], b["cnt"], cls))
    order = ["preview-VARIES", "block-absent-in-some-preview-frame",
             "preview-CONST / video-differs", "external-buffer", "CONST"]
    rows.sort(key=lambda r: (order.index(r[3]), r[0], r[1]))
    from collections import Counter
    cnt = Counter(r[3] for r in rows)
    txt = ["| page | off | words | class | note |", "|---|---|---|---|---|"]
    for pg, off, c, cls in rows:
        note = "first word = DMA base / frame seq" if off in DRIVER_OWNED else ""
        txt.append("| p%d | 0x%05x | %d | %s | %s |" % (pg, off, c, cls, note))
    head = ("<!-- generated by tools/vcq_replay.py classify -->\n"
            "# Vendor MAIN CQ block classification\n\n"
            "%d blocks over %d dumps: %s\n" % (len(rows), len(snaps), dict(cnt)))
    body = head + "\n".join(txt) + "\n"
    if out_md:
        open(out_md, "w", encoding="utf-8").write(body)
        print(dict(cnt))
        print("written:", out_md)
    else:
        print(body)


# --------------------------------------------------------------------------- #
def parse_header(fn=HEADER):
    src = open(fn, encoding="utf-8", errors="replace").read()
    arrs = {}
    for m in re.finditer(r"static const u32 (rubens_vcq_\d+)\[\d*\]\s*=\s*\{(.*?)\};",
                         src, re.S):
        arrs[m.group(1)] = [int(w, 16) for w in re.findall(r"0x[0-9a-fA-F]+", m.group(2))]
    rows = [(int(m.group(1), 16), int(m.group(2)), m.group(3))
            for m in re.finditer(r"\{\s*(0x[0-9a-fA-F]+),\s*(\d+),\s*(rubens_vcq_\d+)\s*\}",
                                 src)]
    return arrs, rows


def cmd_header():
    tpl = parse_template()
    exp = [b for b in tpl if b["pg"] == 3 and b["off"] not in HDR_EXCL]
    arrs, rows = parse_header()
    print("expected p3 blocks (page-3 template minus driver-owned) = %d, words = %d"
          % (len(exp), sum(b["cnt"] for b in exp)))
    print("header rows = %d" % len(rows))
    bad = 0
    for i in range(max(len(exp), len(rows))):
        e = exp[i] if i < len(exp) else None
        r = rows[i] if i < len(rows) else None
        if e is None or r is None:
            print("row %d: only %s side" % (i, "template" if r is None else "header")); bad += 1
            continue
        off, cnt, name = r
        if off != e["off"] or cnt != e["cnt"] or arrs.get(name) != e["vals"]:
            diff = sum(1 for a, b in zip(arrs.get(name, []), e["vals"]) if a != b)
            print("row %2d: header %05x/%d vs template %05x/%d, %d word diff"
                  % (i, off, cnt, e["off"], e["cnt"], diff))
            bad += 1
    print("RESULT:", "OK — generated header is a faithful copy" if bad == 0
          else "%d differing row(s)" % bad)


def cmd_tbl():
    tpl = parse_template()
    by = {}
    for b in tpl:
        by.setdefault(b["off"], []).append(b)
    for fn in sorted(glob.glob(os.path.join(TABLES, "tbl_*.bin"))):
        off = int(re.search(r"tbl_([0-9a-f]+)\.bin", fn).group(1), 16)
        raw = open(fn, "rb").read()
        cands = by.get(off)
        if not cands:
            print("%-18s %5d B  no template block" % (os.path.basename(fn), len(raw)))
            continue
        b = cands[0]
        n = len(raw) // 4
        be = list(struct.unpack(">%dI" % n, raw))
        le = list(struct.unpack("<%dI" % n, raw))
        tag = ("BE match" if be == b["vals"] else
               "LE match" if le == b["vals"] else
               "MISMATCH (first 4: %08x %08x %08x %08x)"
               % tuple(le[:4]))
        print("%-18s %5d B  words=%3d tpl cnt=%3d  %s"
              % (os.path.basename(fn), len(raw), n, b["cnt"], tag))


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else "check"
    if cmd == "check":
        cmd_check(sys.argv[2:])
    elif cmd == "classify":
        cmd_classify(sys.argv[2] if len(sys.argv) > 2 else None)
    elif cmd == "header":
        cmd_header()
    elif cmd == "tbl":
        cmd_tbl()
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
