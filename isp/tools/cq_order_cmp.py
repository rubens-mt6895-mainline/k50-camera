#!/usr/bin/env python3
"""Compare descriptor ORDER of our composed CQ vs the vendor Force Dump.

Usage:
  cq_order_cmp.py <our-kmsg.log> <vendor-fdump.json> [--table N]

Prints, for both sides: the first descriptors, where the IMGO base descriptor
(0x4880) sits, the last descriptors, and the full list of registers we write
that the vendor table never contains.  Pure stdlib.
"""
import argparse
import json
import re
import sys

RE_KCQ = re.compile(r'RUBENS-KCQCQ M\[(\d+)\] reg=([0-9a-f]+) cnt=(\d+)')
NAME = {
    0x0: 'REG_CTL_EN', 0x60: 'REG_CTL_MISC', 0xa4: 'REG_CAMCTL_FBC_RCNT_INC',
    0xcc: 'CAMCTL SW ctl', 0x100: 'CTL_RAW_INT_EN',
    0x880: 'xsize/ysize block (vendor desc#0)',
    0x890: 'IMGO xsize/ysize/stride', 0xc8: 'SUB ctl',
    0x4880: 'IMGO_R1_BASE',
}


def our_tables(path):
    frames, cur = [], []
    with open(path, errors='ignore') as fh:
        for line in fh:
            m = RE_KCQ.search(line)
            if not m:
                continue
            idx, reg = int(m.group(1)), int(m.group(2), 16)
            if idx == 0 and cur:
                frames.append(cur)
                cur = []
            cur.append(reg)
    if cur:
        frames.append(cur)
    return frames


def vendor_table(path):
    doc = json.load(open(path))
    return [e[1] for e in doc['main']]


def label(reg):
    nm = NAME.get(reg & 0xffff)
    return '%s%s' % (hex(reg), ' (%s)' % nm if nm else '')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('our_log')
    ap.add_argument('vendor_json')
    ap.add_argument('--table', type=int, default=-1)
    a = ap.parse_args()

    tables = our_tables(a.our_log)
    if not tables:
        sys.exit('no RUBENS-KCQCQ lines found (enable p_cqdump=1)')
    ours = tables[a.table]
    vend = vendor_table(a.vendor_json)

    print('our table #%d: %d descs / vendor: %d descs' % (
        a.table % len(tables), len(ours), len(vend)))
    print('first 6 ours  :', [label(r) for r in ours[:6]])
    print('first 6 vendor:', [label(r) for r in vend[:6]])
    print('last 6 ours   :', [label(r) for r in ours[-6:]])
    print('last 6 vendor :', [label(r) for r in vend[-6:]])
    for reg, nm in ((0x4880, 'IMGO base'), (0x60, 'CTL_MISC'), (0xa4, 'FBC_RCNT_INC')):
        o = [i for i, r in enumerate(ours) if (r & 0xffff) == reg]
        v = [i for i, r in enumerate(vend) if (r & 0xffff) == reg]
        print('%-14s ours idx %-12s vendor idx %s' % (
            nm, o if o else 'absent', v if v else 'absent'))

    vs, os_ = set(vend), set(ours)
    print('\nregisters we write that the vendor table lacks (%d):' %
          len([r for r in dict.fromkeys(ours) if r not in vs]))
    for r in dict.fromkeys(ours):
        if r not in vs:
            print('  ', label(r))
    print('\nvendor-only registers (%d):' % len(vs - os_))
    for r in sorted(vs - os_):
        print('  ', label(r))


if __name__ == '__main__':
    main()
