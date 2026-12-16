#!/usr/bin/env python3
"""fix_cali_fmt.py -- 修 [cali] sensor_id 那条 fprintf 的格式串：
十六进制占位符比参数多一个（18 个 %02x 对 17 个实参），gcc 因此报
"format '%d' expects a matching 'int' argument"。删掉一个 %02x 即可。"""
import io
import re
import sys

p = "/mnt/d/K50-Debian/src/ta_host_v100_presence.c"
src = io.open(p, encoding="utf-8").read()

start = src.find('"[cali] sensor_id tag@0x41=0x%02x (want 0xf2)')
if start < 0:
    sys.exit("anchor not found")
end = src.find("mismatch=%d\\n\",", start)
if end < 0:
    sys.exit("tail not found")
seg = src[start:end]
n = seg.count("%02x")
print("hex specs found:", n)
if n != 18:
    sys.exit("expected 18, refusing to edit")
i = seg.rfind("%02x")
new = src[:start] + seg[:i] + seg[i + 4:] + src[end:]
io.open(p, "w", encoding="utf-8", newline="\n").write(new)
print("removed one %%02x -> %d specs" % (n - 1))
