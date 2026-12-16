#!/usr/bin/env python3
"""v7: instrument the SCREEN_ON payload so we can find the byte the TA
tests as `*(arg2 + 0x41)`.

gf_ta_invoke_cmd_entry_point case 0x3f9 (SCREEN_ON) branches on
*(arg2 + 0x41): zero -> log "set mode sleep" + execute_operation(0x34);
non-zero -> (empty fingerlist) log "fingerlist is null set mode sleep" +
execute_operation(9).  Our runs always print the first message, so the
byte is zero.  stock's gf_hal_common_screen_on sets a flag byte to 1 before
invoking 1017, and the CA/TA share a fixed 0x10-byte offset between the CA
payload and the pointer the trustlet sees (host 0x70 == TA 0x60), so the
candidate host offsets are 0x31 (0x41-0x10) and 0x51.

TA_SET_SCREEN_BYTE=<hex offset> makes invoke_cmd stamp 1 at that offset
right before the 1017 call.
"""
import re
import sys

SRC = "src/ta_host.c"
src = open(SRC, encoding="utf-8").read()
orig = src

anchor = "\t*(uint32_t *)cmdbuf = cmd;\n"
add = (anchor +
       "\tif (cmd == CMD_SCREEN_ON) {\n"
       "\t\tconst char *sb = getenv(\"TA_SET_SCREEN_BYTE\");\n"
       "\t\tif (sb) {\n"
       "\t\t\tunsigned long off = strtoul(sb, NULL, 0);\n"
       "\t\t\tif (off < cbsize) {\n"
       "\t\t\t\tcmdbuf[off] = 1;\n"
       "\t\t\t\tfprintf(stderr, \"[host] screen_on byte 0x%lx set to 1\\n\", off);\n"
       "\t\t\t}\n"
       "\t\t}\n"
       "\t}\n")
if anchor not in src:
    sys.exit("anchor not found")
src = src.replace(anchor, add, 1)

if src == orig:
    sys.exit("nothing changed")
open(SRC, "w", encoding="utf-8").write(src)
print("patched v7")
