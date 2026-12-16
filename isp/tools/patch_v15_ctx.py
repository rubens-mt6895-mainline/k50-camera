#!/usr/bin/env python3
"""v15: add a DAC-context dump to the v14 clear loop.

Prints, every ~2 s, the trustlet's expected DAC halfwords (ctx 0x98287c..)
next to what the sensor actually returns for 0x220/0x236/0x238/0x23a, so we
can see exactly which term makes gf_milan_check_sensor_dac_validity fail.
"""
import sys

P = "/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/src/ta_host.c"
src = open(P, encoding="utf-8").read()

OLD = """\t\t\t\t} else if ((it % 20) == 0) {
\t\t\t\t\tfprintf(stderr, "[regclear] #%lu idle r126=0x%04x c8=0x%04x\\n",
\t\t\t\t\t\tit, r126, rc8);
\t\t\t\t}"""

NEW = """\t\t\t\t} else if ((it % 20) == 0) {
\t\t\t\t\tuint16_t d220 = 0, d236 = 0, d238 = 0, d23a = 0;
\t\t\t\t\tsensor_reg(0x0220, 0, &d220);
\t\t\t\t\tsensor_reg(0x0236, 0, &d236);
\t\t\t\t\tsensor_reg(0x0238, 0, &d238);
\t\t\t\t\tsensor_reg(0x023a, 0, &d23a);
\t\t\t\t\tfprintf(stderr, "[regclear] #%lu idle r126=0x%04x c8=0x%04x\\n",
\t\t\t\t\t\tit, r126, rc8);
\t\t\t\t\tfprintf(stderr,
\t\t\t\t\t\t"[dacctx] #%lu gate=0x%08x ctx=0x%04x/0x%04x/0x%04x/0x%04x regs=0x%04x/0x%04x/0x%04x/0x%04x\\n",
\t\t\t\t\t\tit,
\t\t\t\t\t\t*(volatile uint32_t *)(uintptr_t)0x9827c8UL,
\t\t\t\t\t\t*(volatile uint16_t *)(uintptr_t)0x98287cUL,
\t\t\t\t\t\t*(volatile uint16_t *)(uintptr_t)0x98287eUL,
\t\t\t\t\t\t*(volatile uint16_t *)(uintptr_t)0x982880UL,
\t\t\t\t\t\t*(volatile uint16_t *)(uintptr_t)0x982882UL,
\t\t\t\t\t\td220, d236, d238, d23a);
\t\t\t\t}"""

if "[dacctx]" in src:
    print("already patched")
    sys.exit(0)

if OLD not in src:
    print("anchor not found", file=sys.stderr)
    sys.exit(1)

src = src.replace(OLD, NEW, 1)
open(P, "w", encoding="utf-8").write(src)
print("patched v15 dacctx")
