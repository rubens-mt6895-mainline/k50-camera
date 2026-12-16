#!/usr/bin/env python3
"""Diff the CQ table *our* driver builds against the vendor's captured table.

Our driver prints one line per descriptor when p_cq_dump=1:

    RUBENS-CQD[07] ctrl=18040700 reg=0700 iova=3ef70ff24

so a log file is enough to recover the exact block list (page, offset, word
count, value-buffer IOVA) that we hand to the hardware.  Comparing that set
with logs/hyperos/tables/cq_template.txt (the decoded vendor table) gives a
precise "what does the vendor program that we never write" list — the gap
checklist for the port, with no device required.

Usage
-----
  ./cq_ours.py logs/v3_live_page23.log [more.log ...]
  ./cq_ours.py --all-pages logs/v3_live_page23.log     # per-page tables
"""
import glob
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vcq_replay as R

LINE = re.compile(r"RUBENS-CQD\[(\d+)\]\s+ctrl=([0-9a-fA-F]+)\s+reg=([0-9a-fA-F]+)")
COUNTER = re.compile(r"RUBENS-CQDCNT|RUBENS-CQDUMP")


def parse_log(fn):
    """-> {page: {off16: (cnt, iova)}} for the *last* complete dump in fn."""
    dumps, cur, idx_expect = [], {}, 0
    for line in open(fn, encoding="utf-8", errors="replace"):
        m = LINE.search(line)
        if not m:
            continue
        idx = int(m.group(1))
        ctrl = int(m.group(2), 16)
        if idx == 0:
            if cur:
                dumps.append(cur)
            cur = {}
        pg = (ctrl >> 27) & 0x1F
        off = int(m.group(3), 16)
        cnt = ((ctrl >> 16) & 0x1FF) + 1
        iova = 0
        mi = re.search(r"iova=([0-9a-fA-F]+)", line)
        if mi:
            iova = int(mi.group(1), 16)
        cur[(pg, off)] = (cnt, iova)
    if cur:
        dumps.append(cur)
    return dumps


def vendor_sets():
    main, sub = R.split_template(R.parse_template())
    v = {}
    for b in main:
        v[(b["pg"], b["off"])] = (b["cnt"], None)
    return v, {(b["pg"], b["off"]): (b["cnt"], None) for b in sub}


def report(fn, verbose=False):
    dumps = parse_log(fn)
    if not dumps:
        print("%-34s no RUBENS-CQD lines" % os.path.basename(fn))
        return
    ours = dumps[-1]
    vmain, vsub = vendor_sets()
    ours_main = {k: v for k, v in ours.items() if k in vmain or k[0] in (3, 5)}
    miss = [k for k in vmain if k not in ours]
    extra = [k for k in ours if k not in vmain and k not in vsub]
    cntbad = [(k, ours[k][0], vmain[k][0]) for k in vmain
              if k in ours and ours[k][0] != vmain[k][0]]
    words_v = sum(vmain[k][0] for k in vmain)
    words_o = sum(c for k, (c, _) in ours.items() if k in vmain)
    print("%-34s dumps=%d descs=%d | vendor blocks=%d words=%d, ours=%d words=%d, "
          "missing=%d extra=%d cntdiff=%d"
          % (os.path.basename(fn), len(dumps), len(ours), len(vmain), words_v,
             len([k for k in ours if k in vmain]), words_o,
             len(miss), len(extra), len(cntbad)))
    if verbose:
        if miss:
            print("   NOT WRITTEN BY US:")
            for k in sorted(miss):
                print("     p%d %05x cnt=%d" % (k[0], k[1], vmain[k][0]))
        if extra:
            print("   EXTRA (we write, vendor preview table has no such block):")
            for k in sorted(extra):
                print("     p%d %05x cnt=%d" % (k[0], k[1], ours[k][0]))
        for k, oc, vc in cntbad:
            print("   COUNT DIFF p%d %05x ours=%d vendor=%d" % (k[0], k[1], oc, vc))
    return miss, extra, cntbad


def order_report(fn):
    """对比描述符顺序：厂商 MAIN 顺序 vs 我方 dump 顺序（可复现 order 结论）。"""
    import bisect
    dumps = parse_log(fn)
    if not dumps:
        print('%s: no RUBENS-CQD lines' % fn)
        return
    ours = [k for k in dumps[-1] if k[0] in (3, 5)]
    pos = {k: i for i, k in enumerate(ours)}
    vmain, _ = vendor_sets()
    vend = [k for k in vmain if k[0] == 3]
    common = [k for k in vend if k in pos]
    seq = [pos[k] for k in common]
    tails = []
    for x in seq:
        i = bisect.bisect_left(tails, x)
        if i == len(tails):
            tails.append(x)
        else:
            tails[i] = x
    print('%s: vendor MAIN p3=%d, ours=%d, common=%d, LIS=%d (错位 %d)'
          % (os.path.basename(fn), len(vend), len(ours), len(common),
             len(tails), len(common) - len(tails)))
    # DMA base/size 对（+0x10）是否相邻
    print('  base/size 对:')
    for i in range(len(vend) - 1):
        a, b = vend[i], vend[i + 1]
        if b[1] - a[1] == 0x10 and a[1] >= 0x4000:
            pa, pb = pos.get(a), pos.get(b)
            if pa is None or pb is None:
                state = '缺块'
            elif pb - pa == 1:
                state = '相邻 ✓'
            else:
                state = '相隔 %d 块 ✗' % (pb - pa)
            print('    %#06x -> %#06x  ours=%s/%s  %s'
                  % (a[1], b[1], pa, pb, state))


def main():
    if "--order" in sys.argv:
        for f in [a for a in sys.argv[1:] if not a.startswith("--")]:
            order_report(f)
        return
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    verbose = "-v" in sys.argv or "--verbose" in sys.argv
    args = [a for a in args if a not in ("-v", "--verbose")]
    if not args:
        args = sorted(glob.glob(os.path.join(R.ROOT, "logs", "v3_live_*.log")))[-6:]
    for fn in args:
        report(fn, verbose)


if __name__ == "__main__":
    main()
