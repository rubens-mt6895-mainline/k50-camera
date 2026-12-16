#!/usr/bin/env python3
"""Determine raster geometry of presswatch frames + spatial structure.

Frame len = 8405 = 5 * 41^2 = 41 * 205. Candidate shapes: 41x205 / 205x41.
"""
import os
import statistics

D = "/mnt/d/K50-Debian/out/frames"


def load(seq):
    with open(os.path.join(D, "f_%05d_mix.raw" % seq), "rb") as f:
        return f.read()


def rowcol_profiles(b, w, h):
    """w = pixels per row, h = number of rows (w*h == len(b))."""
    rows = [sum(b[i * w:(i + 1) * w]) / w for i in range(h)]
    cols = [sum(b[j::w]) / h for j in range(w)]
    return rows, cols


def lag1(b, w):
    """Mean |x[i+1]-x[i]| along raster order and along row order."""
    n = len(b)
    ras = sum(abs(b[i + 1] - b[i]) for i in range(n - 1)) / (n - 1)
    # along rows (skip row boundaries)
    tot = cnt = 0
    for r in range(len(b) // w):
        base = r * w
        for i in range(base, base + w - 1):
            tot += abs(b[i + 1] - b[i])
            cnt += 1
    return ras, tot / max(cnt, 1)


def main():
    for seq in (90, 800, 1100):
        b = load(seq)
        print("== seq %d ==" % seq)
        for (w, h) in ((41, 205), (205, 41)):
            rows, cols = rowcol_profiles(b, w, h)
            r_sd = statistics.pstdev(rows)
            c_sd = statistics.pstdev(cols)
            ras, row = lag1(b, w)
            print(" shape %dx%d: row-mean sd=%.2f col-mean sd=%.2f lag1(raster)=%.1f lag1(in-row,w=%d)=%.1f"
                  % (w, h, r_sd, c_sd, ras, w, row))
            if seq == 1100:
                lo = sorted(range(len(rows)), key=lambda i: rows[i])[:6]
                print("   darkest rows (idx, mean):", [(i, round(rows[i], 1)) for i in lo])
                hi = sorted(range(len(rows)), key=lambda i: -rows[i])[:4]
                print("   brightest rows:", [(i, round(rows[i], 1)) for i in hi])
    # idle vs press row-mean deltas for the better shape
    a = load(90)
    c = load(1100)
    w, h = 205, 41
    ra, _ = rowcol_profiles(a, w, h)
    rc, _ = rowcol_profiles(c, w, h)
    d = [rc[i] - ra[i] for i in range(h)]
    print("\nidle->press row-mean delta (shape 205x41): min=%.1f max=%.1f avg=%.1f sd=%.1f"
          % (min(d), max(d), sum(d) / h, statistics.pstdev(d)))
    w, h = 41, 205
    ra, _ = rowcol_profiles(a, w, h)
    rc, _ = rowcol_profiles(c, w, h)
    d = [rc[i] - ra[i] for i in range(h)]
    print("idle->press row-mean delta (shape 41x205): min=%.1f max=%.1f avg=%.1f sd=%.1f"
          % (min(d), max(d), sum(d) / h, statistics.pstdev(d)))


if __name__ == "__main__":
    main()
