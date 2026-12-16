#!/usr/bin/env python3
"""Inspect presswatch raw frames: find layout, compare idle vs pressed."""
import os
import sys
import statistics
from collections import Counter

D = "/mnt/d/K50-Debian/out/frames"


def load(seq):
    p = os.path.join(D, "f_%05d_mix.raw" % seq)
    with open(p, "rb") as f:
        return f.read()


def hdr(b, n=24):
    return " ".join("%02x" % x for x in b[:n])


def stats(b, off=0):
    v = b[off:]
    return dict(n=len(v), mean=sum(v) / len(v),
                sd=statistics.pstdev(v),
                mn=min(v), mx=max(v),
                zeros=100.0 * v.count(0) / len(v))


def main():
    seqs = [int(x) for x in sys.argv[1:]] or [90, 800, 1100, 1184]
    for s in seqs:
        b = load(s)
        st = stats(b)
        print("seq=%-5d len=%d hdr=%s" % (s, len(b), hdr(b)))
        print("        mean=%.2f sd=%.2f min=%d max=%d zeros=%.2f%%" %
              (st["mean"], st["sd"], st["mn"], st["mx"], st["zeros"]))
    # where do the two frames diverge?
    a = load(seqs[0])
    for s in seqs[1:]:
        c = load(s)
        n = min(len(a), len(c))
        diffs = [(i, a[i], c[i]) for i in range(n) if a[i] != c[i]]
        print("\ndiff seq%d vs seq%d: %d/%d bytes differ" % (seqs[0], s, len(diffs), n))
        if diffs:
            idx = [d[0] for d in diffs]
            print("  first idx=%d last=%d" % (idx[0], idx[-1]))
            buckets = Counter(i // 100 for i in idx)
            print("  per-100-byte buckets:", sorted(buckets.items())[:20])
    return 0


if __name__ == "__main__":
    sys.exit(main())
