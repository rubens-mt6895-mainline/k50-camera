#!/usr/bin/env python3
"""Multiset (reg,cnt) diff of our composed MAIN CQ vs the vendor Force Dump.

Unlike cq_order_cmp.py (sets + ordering), this compares how many times each
(reg,cnt) pair appears, so "we write X twice, vendor once" shows up as +1.

usage: cq_multiset_diff.py <our-kmsg.log> <vendor-fdump.json> [--table N]
"""
import argparse
import json
import re
import sys
from collections import Counter

RE_KCQ = re.compile(r'RUBENS-KCQCQ M\[(\d+)\] reg=([0-9a-f]+) cnt=(\d+)')


def our_tables(path):
    frames, cur = [], []
    with open(path, errors='ignore') as fh:
        for line in fh:
            m = RE_KCQ.search(line)
            if not m:
                continue
            idx, reg, cnt = int(m.group(1)), int(m.group(2), 16), int(m.group(3))
            if idx == 0 and cur:
                frames.append(cur)
                cur = []
            cur.append((reg, cnt))
    if cur:
        frames.append(cur)
    return frames


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('our_log')
    ap.add_argument('vendor_json')
    ap.add_argument('--table', type=int, default=-1)
    a = ap.parse_args()

    tables = our_tables(a.our_log)
    if not tables:
        sys.exit('no RUBENS-KCQCQ lines (enable p_cqdump=1)')
    ours = Counter(tables[a.table])
    doc = json.load(open(a.vendor_json))
    vend = Counter((e[1], e[2]) for e in doc['main'])

    extra, miss = ours - vend, vend - ours
    print('our MAIN descs: %d   vendor MAIN descs: %d' % (sum(ours.values()),
                                                          sum(vend.values())))
    print('extra descriptors (ours - vendor): %d' % sum(extra.values()))
    for (reg, cnt), n in sorted(extra.items()):
        print('  +%d  reg %#06x cnt %d' % (n, reg, cnt))
    print('missing descriptors (vendor - ours): %d' % sum(miss.values()))
    for (reg, cnt), n in sorted(miss.items()):
        print('  -%d  reg %#06x cnt %d' % (n, reg, cnt))
    pg5 = sum(n for (reg, _), n in miss.items() if (reg >> 16) == 5)
    print('of the missing: page5 = %d, page3 = %d' % (pg5, sum(miss.values()) - pg5))


if __name__ == '__main__':
    main()
