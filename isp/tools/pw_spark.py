#!/usr/bin/env python3
"""ASCII sparkline of 10s-bucketed presswatch mean, for chat reporting."""
import re

LOG = "/mnt/d/K50-Debian/out/pw_mix.log"
RE = re.compile(r"t=(\d+)ms FRAME seq=(\d+) len=(\d+) mean=([\d.]+)")
buckets = {}
with open(LOG, "rb") as f:
    for raw in f:
        m = RE.search(raw.decode("latin-1"))
        if not m:
            continue
        t = int(m.group(1))
        b = t // 10000
        buckets.setdefault(b, []).append(float(m.group(4)))

lo, hi = 112.0, 142.0
chars = " ▁▂▃▄▅▆▇█"
line = ""
for b in range(0, 31):
    v = sum(buckets[b]) / len(buckets[b]) if b in buckets else hi
    k = int((v - lo) / (hi - lo) * (len(chars) - 1))
    line += chars[max(0, min(len(chars) - 1, k))]
print("10s buckets, 142 -> blk, 112 -> full:")
print("[" + line + "]")
for b in range(0, 31):
    if b not in buckets:
        continue
    v = buckets[b]
    print("t=%3ds n=%3d avg=%6.1f min=%6.1f" % (b * 10, len(v), sum(v) / len(v), min(v)))
