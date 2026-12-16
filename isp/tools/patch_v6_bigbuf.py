#!/usr/bin/env python3
"""v6: give the trustlet the large command buffer it visibly assumes.

Evidence: irq_pre_process() keeps its IRQ state machine counter at
*(arg1 + 0x4ff9c) where arg1 is the command buffer the entry point passes
through (gf_ta_invoke_cmd_entry_point case 0x3f8 -> irq_pre_process(arg2)).
0x4ff9c is 327,580 bytes -- far beyond the 16 KiB buffers this host used, so
the counter was landing outside the buffer and could never read as 1, which
is the only value that makes irq_pre_process() call gf_hw_get_irq_type().
The CA's own error path mentions a "ca ta transfer size", i.e. the real
transfer buffer is much bigger than any command payload.

Changes:
  * every `uint8_t cmdbuf[16384];` becomes a static 0x60000-byte buffer
  * invoke_cmd() keeps the tail of that buffer intact when TA_KEEP_TAIL=1,
    so state the trustlet parks beyond the payload survives between commands
"""
import re
import sys

SRC = "src/ta_host.c"
src = open(SRC, encoding="utf-8").read()
orig = src

# 1. buffer size
src, n1 = re.subn(r"uint8_t cmdbuf\[16384\];",
                  "static uint8_t cmdbuf[0x60000];", src)

# 2. keep-the-tail switch inside invoke_cmd
old = "\tmemset(cmdbuf, 0, cbsize);\n\t*(uint32_t *)cmdbuf = cmd;"
new = ("\t{\n"
       "\t\t/* v6: the trustlet keeps its IRQ state machine past the payload\n"
       "\t\t * (irq_pre_process: *(arg1 + 0x4ff9c)).  Clearing the whole\n"
       "\t\t * transfer buffer wipes it on every command, so optionally\n"
       "\t\t * clear only the payload area. */\n"
       "\t\tsize_t clear = cbsize;\n"
       "\t\tif (getenv(\"TA_KEEP_TAIL\") && len && len <= cbsize)\n"
       "\t\t\tclear = len;\n"
       "\t\tmemset(cmdbuf, 0, clear);\n"
       "\t}\n"
       "\t*(uint32_t *)cmdbuf = cmd;")
if old not in src:
    sys.exit("invoke_cmd preamble not found")
src = src.replace(old, new, 1)

if src == orig:
    sys.exit("nothing changed")
open(SRC, "w", encoding="utf-8").write(src)
print("patched: %d buffer declarations" % n1)
