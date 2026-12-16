#!/usr/bin/env python3
"""Generate a page-5 (CAM_YUV, camsys 0x1a050000 = raw_base+0x20000) MAIN CQ
table header from the decoded vendor preview capture.

Why this exists: `mtk_cam-yuv-tbl.h` was rebuilt from a *MIUI photo* dmesg
capture, which is a different scene/format than the preview stream we port.
Compared against the preview capture it has the same 74-block layout but 54
blocks carry different values (13 of them differ in >30% of their words, e.g.
0x1180 246/257 words, 0x3600 32/35).  This generator emits the preview-true
table so the choice can be made with data in hand once the device is back.

Output is a *data* header: nothing includes it yet, so the build is unchanged.
Wiring it up (behind a module parameter, like p_vendor_cq) is a deliberate
later step.

Usage
-----
  ./gen_vendor_p5.py [--write]
  ./gen_vendor_p5.py --diff        # compare against the current yuv header
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vcq_replay as R

CAM = os.path.join(R.ROOT, "out", "isp_port", "drivers", "media", "platform",
                   "mtk-isp", "camsys", "isp7_1", "cam")
OUT = os.path.join(CAM, "mtk_cam-raw-vendor-cq5-tbl.h")
OLD = os.path.join(CAM, "mtk_cam-yuv-tbl.h")

# Page-5 blocks whose first word is a DMA base address: our driver must
# substitute its own buffer IOVA (and the pair +0x10 carries the msb/lsb of
# the next engine register set), so only the non-DMA words are replayed.
DMA_FIRST = {0x4200, 0x42b0, 0x44c0, 0x4570, 0x4780, 0x47c0, 0x4880, 0x48c0,
             0x4900, 0x4a40, 0x4bc0}


def blocks():
    main, _ = R.split_template(R.parse_template())
    return [b for b in main if b["pg"] == 5]


def gen():
    bs = blocks()
    hdr = """/* SPDX-License-Identifier: GPL-2.0 */
/* Exact vendor CAM_YUV page-5 MAIN CQ table, preview steady state.
 *
 * Source: logs/hyperos/tables/cq_template.txt (decoded from the stock
 * HyperOS force-dump of the *preview* stream, seq 4475), verified against
 * dump_4473/4474/4475 by tools/vcq_replay.py check and against
 * logs/hyperos/tables/tbl_*.bin by tools/vcq_replay.py tbl.
 *
 * Address space: a descriptor ctrl carries absolute camsys address bits
 * [20:0], so page 5 == 0x1a050000 == raw_base(0x1a030000) + 0x20000, the
 * CAM_YUV twin bank of the raw block.
 *
 * Blocks tagged "DMA" carry a buffer IOVA in word 0 and must be
 * overwritten by the driver; the remaining words are safe to replay
 * verbatim.  Generated; do not hand-edit. */
#ifndef _MTK_CAM_RAW_VENDOR_CQ5_TBL_H
#define _MTK_CAM_RAW_VENDOR_CQ5_TBL_H

"""
    out = [hdr.rstrip("\n")]
    for i, b in enumerate(bs):
        out.append("static const u32 rubens_vcq5_%d[%d] = {" % (i, b["cnt"]))
        for j in range(0, b["cnt"], 8):
            chunk = ", ".join("0x%08x" % v for v in b["vals"][j:j + 8])
            out.append("\t" + chunk + ",")
        out.append("};")
    out.append("")
    out.append("static const struct rubens_yuv_main_block rubens_vcq5_tbl[] = {")
    for i, b in enumerate(bs):
        tag = " /* DMA */" if b["off"] in DMA_FIRST else ""
        out.append("\t{ 0x%04x, %4d, rubens_vcq5_%d },%s"
                   % (b["off"], b["cnt"], i, tag))
    out.append("};")
    out.append("")
    out.append("#define RUBENS_VCQ5_NUM\tARRAY_SIZE(rubens_vcq5_tbl)")
    out.append("")
    out.append("#endif /* _MTK_CAM_RAW_VENDOR_CQ5_TBL_H */")
    return "\n".join(out) + "\n"


def parse_old():
    src = open(OLD, encoding="utf-8", errors="replace").read()
    arrs = {m.group(1): [int(w, 16) for w in
                         re.findall(r"0x[0-9a-fA-F]+", m.group(2))]
            for m in re.finditer(
                r"static const u32 (rubens_yuv_main_\d+)\[\d*\]\s*=\s*\{(.*?)\};",
                src, re.S)}
    rows = {int(m.group(1), 16): (int(m.group(2)), arrs.get(m.group(3), []))
            for m in re.finditer(
                r"\{\s*(0x[0-9a-fA-F]+),\s*(\d+),\s*(rubens_yuv_main_\d+)\s*\}",
                src)}
    return rows


def diff():
    old = parse_old()
    print("| off | words | differing | note |")
    print("|---|---|---|---|")
    tot = 0
    for b in blocks():
        o = old.get(b["off"])
        if not o:
            print("| 0x%04x | %d | - | absent from mtk_cam-yuv-tbl.h |" % (b["off"], b["cnt"]))
            continue
        n = sum(1 for x, y in zip(o[1], b["vals"]) if x != y)
        if not n:
            continue
        tot += 1
        note = "DMA base word" if b["off"] in DMA_FIRST else ""
        if n > 4:
            note = (note + ", " if note else "") + "payload table differs"
        print("| 0x%04x | %d | %d | %s |" % (b["off"], b["cnt"], n, note))
    print("\n%d of %d page-5 blocks differ from mtk_cam-yuv-tbl.h"
          % (tot, len(blocks())))


def main():
    if "--diff" in sys.argv:
        diff()
    elif "--write" in sys.argv:
        open(OUT, "w", encoding="utf-8").write(gen())
        print("written:", OUT)
    else:
        sys.stdout.write(gen()[:1200] + "\n... (use --write)\n")


if __name__ == "__main__":
    main()
