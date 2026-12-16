#!/usr/bin/env python3
"""Summarise RUBENS-FDORDER hd=/imgo= pairs from a kmsg/dmesg log.

Usage: fdorder_probe.py <log> [--json]

Verdict logic (see docs/FRONTIER_20261127.md):
  * hd == imgo for most frames -> we retire the buffer the hardware is still
    writing (retire too early).
  * imgo stays at one value while hd walks forward -> IMGO stalled: hardware
    stopped consuming the CQ ring after the first buffer(s).
  * hd != imgo and both move -> retire timing fine; look past the CQ engine.
"""
import re
import sys
import json

RE = re.compile(
    r"RUBENS-FDORDER hw=(?P<hw>-?\d+) head=(?P<head>\d+) vbuf=(?P<vbuf>\d+) "
    r"pcnt=(?P<pcnt>\d+).*?hd=(?P<hd>0x[0-9a-fA-F]+|\d+) imgo=(?P<imgo>0x[0-9a-fA-F]+|\d+)")


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    path = sys.argv[1]
    rows = []
    with open(path, "r", errors="replace") as f:
        for line in f:
            m = RE.search(line)
            if not m:
                continue
            rows.append(dict(
                hw=int(m.group("hw")), head=int(m.group("head")),
                vbuf=int(m.group("vbuf")), pcnt=int(m.group("pcnt")),
                hd=int(m.group("hd"), 0), imgo=int(m.group("imgo"), 0)))
    if not rows:
        print("no RUBENS-FDORDER hd=/imgo= lines (old module or param off)")
        return 1

    same = sum(1 for r in rows if r["hd"] == r["imgo"])
    distinct_imgo = len({r["imgo"] for r in rows})
    distinct_hd = len({r["hd"] for r in rows})
    if same * 2 >= len(rows):
        verdict = "RETIRE-TOO-EARLY (hd == imgo in %d/%d)" % (same, len(rows))
    elif distinct_imgo <= 2:
        verdict = "IMGO-STALLED (imgo took only %d value(s) while hd took %d)" % (
            distinct_imgo, distinct_hd)
    else:
        verdict = "RETIRE-OK (imgo advanced %d values, hd %d)" % (
            distinct_imgo, distinct_hd)

    out = dict(count=len(rows), same=round(same / len(rows), 3),
               imgo_values=distinct_imgo, hd_values=distinct_hd,
               verdict=verdict)
    if "--json" in sys.argv:
        print(json.dumps(out, indent=2))
    else:
        print("FDORDER lines : %d" % out["count"])
        print("hd == imgo    : %d (%.0f%%)" % (same, 100 * out["same"]))
        print("distinct imgo : %d   distinct hd : %d" % (distinct_imgo, distinct_hd))
        print("VERDICT       : %s" % verdict)
        print("\nfirst/last 6 pairs:")
        for r in rows[:6] + (["..."] if len(rows) > 12 else []) + rows[-6:]:
            if r == "...":
                print("  ...")
                continue
            print("  seq=%-3d vbuf=%-3d pcnt=%d  hd=%#011x imgo=%#011x %s" % (
                r["head"], r["vbuf"], r["pcnt"], r["hd"], r["imgo"],
                "SAME" if r["hd"] == r["imgo"] else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
