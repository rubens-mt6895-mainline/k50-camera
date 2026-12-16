#!/usr/bin/env python3
"""v8: diagnostic probe for the IRQ state-machine counter.

`gf_hw_get_irq_type()` in `irq_pre_process`
(re/src/gf_irq/irq_pre_process__00432b98.c:127-160) is only reached when
`*(arg1 + 0x4ff9c) == 1`.  With the big buffer we can now read that word: it
is 0 in every run, so the chip's status register is never read.

`irqbuf` is exactly 0x50000 bytes, i.e. the trustlet keeps that state word in
the tail of the transfer buffer.

TA_STEP_ONE=1 stamps 1 there before each 1016 so we can see what the chip
would report if the gate were open.  Probe only: the real writer of that word
is still unknown.
"""
import sys

SRC = "src/ta_host.c"
src = open(SRC, encoding="utf-8").read()
orig = src

anchor = ("\t\t*(uint32_t *)irqbuf = CMD_IRQ;\n"
          "\t\tta_invoke(req, irqbuf, irqsize);\n")
add = ("\t\t*(uint32_t *)irqbuf = CMD_IRQ;\n"
       "\t\tif (getenv(\"TA_STEP_ONE\") && irqsize > 0x4ff9c + 4)\n"
       "\t\t\t*(uint32_t *)(irqbuf + 0x4ff9c) = 1;\n"
       "\t\tta_invoke(req, irqbuf, irqsize);\n")
if anchor not in src:
    sys.exit("anchor not found")
src = src.replace(anchor, add, 1)

if src == orig:
    sys.exit("nothing changed")
open(SRC, "w", encoding="utf-8").write(src)
print("patched v8")
