#!/usr/bin/env python3
"""Count raw_servant_append / cq_append registrations per function in libccd.

Why: `camsys_raw_compose` explicitly appends ~87 descriptors, but the vendor's
captured CQ has 147 MAIN descriptors.  `raw_servant_append` only records a 64 B
request (max 160 slots); the descriptors themselves are emitted later by
`raw_servant_finalize`, one (or more) per recorded request.  If the branches
record exactly 147-87=60..61 requests, the 147 is fully explained.

Usage:
  ./libccd_regs.py            # per-function counts, biggest first
  ./libccd_regs.py --branch   # only config_*_branch functions, in order
"""
import collections
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
ASM = os.path.join(ROOT, "isp_reverse", "tools_proto", "out", "libccd.asm")

FUNC = re.compile(r"^([0-9a-f]{16}) <([^>]+)>:")
CALL = re.compile(r"\b(?:bl|b)\s+([0-9a-f]+) <([^>+]+)@plt>")


def scan():
    regs = collections.Counter()
    cq = collections.Counter()
    order = []
    cur = "?"
    for line in open(ASM, encoding="utf-8", errors="replace"):
        m = FUNC.match(line)
        if m:
            cur = m.group(2).split("@@")[0]
            if cur not in order:
                order.append(cur)
            continue
        c = CALL.search(line)
        if not c:
            continue
        name = c.group(2)
        if name.startswith("raw_servant_append"):
            regs[cur] += 1
        elif name.startswith("cq_append"):
            cq[cur] += 1
    return regs, cq, order


def main():
    regs, cq, order = scan()
    only_branch = "--branch" in sys.argv
    rows = [(f, regs.get(f, 0), cq.get(f, 0)) for f in order]
    if only_branch:
        rows = [r for r in rows if "config_" in r[0] or "finalize" in r[0]
                or "raw_servant_init" in r[0] or "compose" in r[0]]
    else:
        rows = sorted([r for r in rows if r[1] or r[2]],
                      key=lambda r: (-r[1], -r[2]))
    print("%-42s %8s %8s" % ("function", "record", "cq_append"))
    for f, r, c in rows:
        print("%-42s %8d %8d" % (f[:42], r, c))
    print()
    print("total raw_servant_append records: %d" % sum(regs.values()))
    print("total cq_append* calls          : %d" % sum(cq.values()))


if __name__ == "__main__":
    main()
