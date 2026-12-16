#!/usr/bin/env python3
"""Statistics for raw pressgate / presswatch frames (8405-byte payloads).

usage: python3 tools/pg_stats.py <dir-or-file> [...]
"""
import glob
import os
import statistics
import sys


def stats(path):
    with open(path, "rb") as fh:
        b = fh.read()
    n = len(b)
    mean = sum(b) / n
    return dict(
        name=os.path.basename(path),
        n=n,
        mean=mean,
        std=statistics.pstdev(b),
        zeros=100.0 * b.count(0) / n,
        mn=min(b),
        mx=max(b),
    )


def main(argv):
    paths = []
    for a in argv[1:]:
        if os.path.isdir(a):
            paths.extend(sorted(glob.glob(os.path.join(a, "*.raw"))))
        else:
            paths.append(a)
    if not paths:
        print("no input", file=sys.stderr)
        return 2
    for p in paths:
        s = stats(p)
        print(
            "%-22s len=%d mean=%6.1f std=%5.1f zeros=%5.2f%% min=%3d max=%3d"
            % (s["name"], s["n"], s["mean"], s["std"], s["zeros"], s["mn"], s["mx"])
        )
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
