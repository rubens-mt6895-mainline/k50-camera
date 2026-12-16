#!/usr/bin/env python3
"""Segment a presswatch frame series into press/release episodes.

usage: pw_segments.py <frames.txt> [threshold]
Frames file columns: t_ms seq mean std zeros
"""
import sys


def load(path):
    out = []
    with open(path) as f:
        for line in f:
            p = line.split()
            if len(p) < 5:
                continue
            out.append((int(p[0]), int(p[1]), float(p[2]), float(p[3]), float(p[4])))
    return out


def main():
    path = sys.argv[1]
    thr = float(sys.argv[2]) if len(sys.argv) > 2 else 135.0
    fr = load(path)
    print("frames=%d  threshold=mean<%.1f" % (len(fr), thr))
    idle = [f[2] for f in fr if f[2] >= thr]
    press = [f[2] for f in fr if f[2] < thr]
    print("idle: n=%d min=%.1f max=%.1f median=%.1f" % (
        len(idle), min(idle), max(idle), sorted(idle)[len(idle) // 2]))
    if press:
        print("press: n=%d min=%.1f max=%.1f" % (len(press), min(press), max(press)))
    # contiguous press episodes (merge gaps < 1000 ms without a press frame)
    eps = []
    cur = None
    for f in fr:
        hit = f[2] < thr
        if hit:
            if cur is None:
                cur = dict(start=f[0], end=f[0], n=0, vmin=f[2], seqs=[])
            cur["end"] = f[0]
            cur["n"] += 1
            cur["vmin"] = min(cur["vmin"], f[2])
            cur["seqs"].append(f[1])
        else:
            if cur is not None:
                eps.append(cur)
                cur = None
    if cur is not None:
        eps.append(cur)
    print("\nepisodes (>=2 frames):")
    prev_end = None
    for e in eps:
        if e["n"] < 2:
            continue
        dur = e["end"] - e["start"]
        gap = "" if prev_end is None else " gap_before=%.1fs" % ((e["start"] - prev_end) / 1000.0)
        print("  t=%6.1f~%6.1f s  dur=%4.1fs  frames=%3d  vmin=%.1f%s"
              % (e["start"] / 1000.0, e["end"] / 1000.0, dur / 1000.0, e["n"], e["vmin"], gap))
        prev_end = e["end"]
    # transition sharpness: print frames around the first two episode starts
    print("\ntransitions (3 frames before / after onset):")
    for e in [x for x in eps if x["n"] >= 2][:3]:
        idx = [i for i, f in enumerate(fr) if f[0] == e["start"]][0]
        for i in range(max(0, idx - 3), min(len(fr), idx + 3)):
            t, s, m, sd, z = fr[i]
            print("   t=%7.2fs mean=%6.1f std=%5.1f zeros=%.2f%%" % (t / 1000.0, m, sd, z))
        # release side
        jdx = [i for i, f in enumerate(fr) if f[0] == e["end"]][0]
        print("   release:")
        for i in range(max(0, jdx - 1), min(len(fr), jdx + 4)):
            t, s, m, sd, z = fr[i]
            print("   t=%7.2fs mean=%6.1f std=%5.1f zeros=%.2f%%" % (t / 1000.0, m, sd, z))
        print()
    return 0


if __name__ == "__main__":
    sys.exit(main())
