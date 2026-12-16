#!/usr/bin/env python3
"""Sample the goodix INT counter + driver finger state, 5x/second.

IRQ line is " 98: <8 cpu counts> mt-eint 136 Edge spi0.0"; the earlier shell
version picked the IRQ label instead of the counts (tr -s ' ' shifts the fields),
which is why fp_int_sampler.sh output was useless.  This one sums the numeric
fields between the colon and "mt-eint".
"""
import re
import sys
import time

OUT = sys.argv[1] if len(sys.argv) > 1 else "/home/k50/fp_int_press.log"
DUR = float(sys.argv[2]) if len(sys.argv) > 2 else 300.0
PAT = re.compile(r"^\s*\d+:\s+(.*?)\s+mt-eint\s+\d+\s+\S+\s+(\S+)")
SYS = "/sys/bus/spi/devices/spi0.0/"


def read_attr(name):
    try:
        with open(SYS + name) as fh:
            return fh.read().strip()
    except OSError:
        return "?"


def sample():
    cnt = None
    try:
        with open("/proc/interrupts") as fh:
            for line in fh:
                m = PAT.match(line)
                if m:
                    vals = [int(v) for v in m.group(1).split() if v.isdigit()]
                    cnt = sum(vals)
                    break
    except OSError:
        pass
    return cnt, read_attr("finger"), read_attr("powered")


end = time.time() + DUR
with open(OUT, "w") as fh:
    while time.time() < end:
        c, f, p = sample()
        now = time.time()
        stamp = time.strftime("%H:%M:%S") + f".{int(now * 1000) % 1000:03d}"
        fh.write(f"{stamp} cnt={c} finger={f} pwr={p}\n")
        fh.flush()
        time.sleep(0.2)
