#!/usr/bin/env python3
"""v13: raw register watch on the IRQ-status register.

Bypasses the trustlet state machine entirely: after bring-up we just read
0x0126 (the register the retail HAL reads to get 0x0002/0x0004) and 0x00c8
every 100 ms, printing every change.  This answers the only open question
left -- does this chip latch a finger-down bit at all -- without sending
1016 into the no-event branch.
"""
import sys

P = "/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/src/ta_host.c"
src = open(P, encoding="utf-8").read()

ANCHOR = "\t\t\t/* v12: stock is edge driven."
BLOCK = """\t\t\tif (getenv("TA_REG_WATCH")) {
\t\t\t\t/* v13: pure register watch -- no 1016, no trustlet state. */
\t\t\t\tuint16_t r126 = 0, rc8 = 0, r124 = 0;
\t\t\t\tlong q1 = sensor_reg(0x0126, 0, &r126);
\t\t\t\tlong q2 = sensor_reg(0x00c8, 0, &rc8);
\t\t\t\tlong q3 = sensor_reg(0x0124, 0, &r124);
\t\t\t\tstatic unsigned long it;
\t\t\t\tstatic uint16_t last = 0xffff;
\t\t\t\tit++;
\t\t\t\tif (r126 != last || (it % 10) == 0)
\t\t\t\t\tfprintf(stderr,
\t\t\t\t\t\t"[regwatch] #%lu r126=0x%04x(q=%ld) c8=0x%04x(q=%ld) r124=0x%04x(q=%ld)\\n",
\t\t\t\t\t\tit, r126, q1, rc8, q2, r124, q3);
\t\t\t\tlast = r126;
\t\t\t\tusleep(100 * 1000);
\t\t\t\tcontinue;
\t\t\t}
"""

if "TA_REG_WATCH" in src:
    print("already patched")
    sys.exit(0)

if ANCHOR not in src:
    print("anchor not found", file=sys.stderr)
    sys.exit(1)

src = src.replace(ANCHOR, BLOCK + ANCHOR, 1)
open(P, "w", encoding="utf-8").write(src)
print("patched v13 regwatch")
