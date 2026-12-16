#!/usr/bin/env python3
"""Analyse presswatch output: time series + raw-frame profiles.

usage: pw_analyze.py <log> [--frames <dir>] [--low <threshold>] [--profile t1,t2,...]
"""
import re
import sys
import os
import statistics

FRAME_RE = re.compile(
    r"t=(\d+)ms FRAME seq=(\d+) len=(\d+) mean=([\d.]+) std=([\d.]+) "
    r"min=(\d+) max=(\d+) zeros=([\d.]+)%"
)

W = 0x53            # 83 columns (typical goodix GF5288 style) - refined below
H = None


def parse(log_path):
    frames = []
    with open(log_path, "rb") as f:
        for raw in f:
            line = raw.decode("latin-1")
            if "FRAME" not in line:
                continue
            m = FRAME_RE.search(line)
            if not m:
                continue
            t, seq, ln, mean, std, mn, mx, z = m.groups()
            frames.append(dict(t=int(t), seq=int(seq), len=int(ln),
                               mean=float(mean), std=float(std),
                               min=int(mn), max=int(mx), zeros=float(z)))
    return frames


def guess_shape(n):
    """Find plausible (rows, cols) for a raw pixel count."""
    cands = []
    for rows in range(40, 400):
        if n % rows:
            continue
        cols = n // rows
        if 30 <= cols <= 400 and rows >= cols * 0.6:
            cands.append((rows, cols))
    return cands


def profile(data):
    n = len(data)
    vals = list(data)
    mean = sum(vals) / n
    sd = statistics.pstdev(vals)
    rows = []
    for (r, c) in guess_shape(n):
        # row-wise mean spread tells which shape is plausible
        rm = [sum(vals[i * c:(i + 1) * c]) / c for i in range(r)]
        cm = [sum(vals[j::c]) / r for j in range(c)]
        rows.append((r, c, statistics.pstdev(rm), statistics.pstdev(cm)))
    return n, mean, sd, rows


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1
    log = sys.argv[1]
    frames = parse(log)
    print(f"frames={len(frames)}")
    if not frames:
        return 1
    means = [f["mean"] for f in frames]
    print("mean: avg=%.2f min=%.2f max=%.2f" % (sum(means) / len(means), min(means), max(means)))
    low = 136.0
    prof = None
    for a in sys.argv[2:]:
        if a.startswith("--low="):
            low = float(a.split("=")[1])
        elif a.startswith("--dir="):
            prof = a.split("=")[1]
    flagged = [f for f in frames if f["mean"] < low]
    print(f"below {low}: {len(flagged)}")
    for f in flagged[:80]:
        print("  t=%sms seq=%d mean=%.1f std=%.1f zeros=%.2f%%" %
              (f["t"], f["seq"], f["mean"], f["std"], f["zeros"]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
