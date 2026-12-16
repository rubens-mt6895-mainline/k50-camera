#!/usr/bin/env python3
"""Summarize fp_int_sampler.sh output: edges per second, touch bursts, attr changes."""
import re
import sys
from collections import Counter

path = sys.argv[1] if len(sys.argv) > 1 else "/home/k50/fp_int_press.log"
rows = []
for line in open(path, errors="replace"):
    m = re.search(r"^(\d\d:\d\d:\d\d\.\d+)\s+cnt=(\d+)\s+finger=(\S+)\s+pwr=(\S+)", line)
    if m:
        rows.append((m.group(1), int(m.group(2)), m.group(3), m.group(4)))
if not rows:
    print("no samples")
    raise SystemExit(0)
print(f"samples={len(rows)} first={rows[0][0]} last={rows[-1][0]} "
      f"cnt {rows[0][1]} -> {rows[-1][1]} total_edges={rows[-1][1] - rows[0][1]}")

per_sec = Counter()
bursts = []
prev_c = None
for t, c, f, p in rows:
    if prev_c is not None:
        d = c - prev_c
        if d < 0:
            d = 0
        per_sec[t[:8]] += d
        if d >= 2:
            bursts.append((t, d, f, p))
    prev_c = c

print("edges per second (only non-zero):")
for sec in sorted(per_sec):
    if per_sec[sec]:
        print(f"  {sec} {per_sec[sec]}")
print(f"bursts (delta>=2): {len(bursts)}")
for t, d, f, p in bursts[:60]:
    print(f"  {t} +{d} finger={f} pwr={p}")
print("finger attr values:", dict(Counter(r[2] for r in rows)))
print("pwr attr values:", dict(Counter(r[3] for r in rows)))
