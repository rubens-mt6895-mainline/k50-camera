#!/usr/bin/env python3
"""v14: regwatch + W1C clear.

Same 10 Hz register watch as v13, but when TA_REG_CLEAR=1 it also writes the
observed 0x0126 value back into 0x0124 (the write-1-to-clear register the
retail HAL uses) and re-reads.  That separates "bit latched forever" from
"bit means finger-down right now".
"""
import sys

P = "/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/src/ta_host.c"
src = open(P, encoding="utf-8").read()

ANCHOR = '\t\t\tif (getenv("TA_REG_WATCH")) {'
BLOCK = """\t\t\tif (getenv("TA_REG_CLEAR")) {
\t\t\t\t/* v14: read 0x0126, clear it via W1C 0x0124, re-read. */
\t\t\t\tuint16_t r126 = 0, rc8 = 0, back = 0, wv = 0;
\t\t\t\tlong q1 = sensor_reg(0x0126, 0, &r126);
\t\t\t\tlong q2 = sensor_reg(0x00c8, 0, &rc8);
\t\t\t\tlong qw;
\t\t\t\tstatic unsigned long it;
\t\t\t\tit++;
\t\t\t\tif (r126 != 0 && r126 != 0xffff) {
\t\t\t\t\twv = r126;
\t\t\t\t\tqw = sensor_reg(0x0124, 1, &wv);
\t\t\t\t\tsensor_reg(0x0126, 0, &back);
\t\t\t\t\tfprintf(stderr,
\t\t\t\t\t\t"[regclear] #%lu seen=0x%04x(q=%ld) c8=0x%04x(q=%ld) wr=%ld -> r126=0x%04x\\n",
\t\t\t\t\t\tit, r126, q1, rc8, q2, qw, back);
\t\t\t\t} else if ((it % 20) == 0) {
\t\t\t\t\tfprintf(stderr, "[regclear] #%lu idle r126=0x%04x c8=0x%04x\\n",
\t\t\t\t\t\tit, r126, rc8);
\t\t\t\t}
\t\t\t\tusleep(100 * 1000);
\t\t\t\tcontinue;
\t\t\t}
"""

if "TA_REG_CLEAR" in src:
    print("already patched")
    sys.exit(0)

if ANCHOR not in src:
    print("anchor not found", file=sys.stderr)
    sys.exit(1)

src = src.replace(ANCHOR, BLOCK + ANCHOR, 1)
open(P, "w", encoding="utf-8").write(src)
print("patched v14 clear")
