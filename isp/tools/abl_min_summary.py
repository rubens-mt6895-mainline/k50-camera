#!/usr/bin/env python3
"""abl_min_summary.py —— 汇总 out/ondevice/ablate_min.sh 的批量输出。"""
import re
import sys
from collections import defaultdict

path = sys.argv[1] if len(sys.argv) > 1 else "logs/ablate_min_20261126.out"
cur = None
rows = []
for l in open(path, errors="replace"):
    m = re.match(r"###### ab_(\S+)_r(\d+)$", l.strip())
    if m:
        cur = {"cfg": m.group(1), "r": int(m.group(2)), "frames": None,
               "desc": set(), "verdict": None}
        rows.append(cur)
        continue
    if cur is None:
        continue
    m = re.search(r"captured (\d+)/(\d+)", l)
    if m:
        cur["frames"] = int(m.group(1))
    m = re.search(r"desc_size=(\d+) descs=(\d+)", l)
    if m:
        cur["desc"].add("%s/%s" % (m.group(1), m.group(2)))
    m = re.search(r"verdict=(\w+)", l)
    if m:
        cur["verdict"] = m.group(1)

by = defaultdict(list)
for r in rows:
    by[r["cfg"]].append(r)
print("%-22s %-18s %-16s %s" % ("config", "frames", "desc_size/descs", "verdicts"))
for c in by:
    rs = by[c]
    print("%-22s %-18s %-16s %s" % (
        c, ",".join("-" if r["frames"] is None else str(r["frames"]) for r in rs),
        ";".join(sorted(set().union(*[r["desc"] for r in rs]))) or "-",
        ",".join(r["verdict"] or "-" for r in rs)))
print()
for c in by:
    rs = by[c]
    good = sum(1 for r in rs if r["verdict"] == "good")
    anyf = sum(1 for r in rs if r["frames"])
    print("%-22s good=%d/%d captured>0=%d/%d" % (c, good, len(rs), anyf, len(rs)))
print("RESULT: min-core fails=%d/3 (structural minimum not found)" % (
    sum(1 for r in by.get("l4_min_core", []) if not r["frames"])))
