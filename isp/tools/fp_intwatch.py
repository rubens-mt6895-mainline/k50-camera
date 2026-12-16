#!/usr/bin/env python3
"""Sample the goodix INT line (mt-eint 136 / spi0.0) and the driver's finger latch.

usage: fp_intwatch.py <outfile> <seconds>
appends lines: HH:MM:SS cnt=<sum of per-cpu counts> d=<delta> finger=<sysfs latch> powered=<rail>
The old shell sampler summed the wrong field (it picked the IRQ number 98), so this
version parses /proc/interrupts properly: per-cpu counts are the fields between the
first ':' and the 'mt-eint' name.
"""
import re
import sys
import time

out = sys.argv[1]
dur = int(sys.argv[2]) if len(sys.argv) > 2 else 60


def counts():
    with open("/proc/interrupts") as f:
        for line in f:
            if "spi0.0" in line and "mt-eint" in line:
                head = line.split(":", 1)[1].split("mt-eint")[0]
                return sum(int(x) for x in re.findall(r"\d+", head))
    return -1


def attr(path):
    try:
        return open(path).read().strip()
    except Exception:
        return "-"


t0 = time.time()
prev = counts()
rows = []
while time.time() - t0 < dur:
    time.sleep(1.0)
    c = counts()
    rows.append((time.strftime("%H:%M:%S"), c, c - prev,
                 attr("/sys/bus/spi/devices/spi0.0/finger"),
                 attr("/sys/bus/spi/devices/spi0.0/powered")))
    prev = c
with open(out, "a") as f:
    for r in rows:
        f.write("%s cnt=%d d=%d finger=%s powered=%s\n" % r)
    f.write("--- %s end (%.0fs)\n" % (time.strftime("%H:%M:%S"), dur))
