#!/usr/bin/env python3
"""Recover the trustlet's command ids from the contiguous GF_CMD_* name table.

The TA keeps its command names as a contiguous block of strings in .rodata
(starting at 0x35c300 in goodixfp.ta).  The ids are a table index + 1000 with a
single index that has no command (there is one hole somewhere after
GF_CMD_CAMERA_CAPTURE).  Four ids are confirmed independently:

    index 21 -> 1021 CAMERA_CAPTURE         (docs/FINGERPRINT_NOTES.md 1.2)
    index 53 -> 1052 TEST_INTERRUPT_PIN
    index 61 -> 1060 TEST_UNTRUSTED_ENROLL
    index 99 -> 1098 TEST_POLLING_IMAGE

Those four pin the hole into the range 22..52, so every name at index >= 53 has
id = 999 + index.  Names at index 22..52 may be either 999+index or 1000+index;
this prints both.

usage: ta_cmds.py <goodixfp.ta> [regex]
"""
import re
import sys

path = sys.argv[1]
filt = re.compile(sys.argv[2], re.I) if len(sys.argv) > 2 else None
d = open(path, "rb").read()

base, end = 0x35c000, 0x362000
entries = []
i = base
while i < end:
    if d[i:i + 7] == b"GF_CMD_":
        j = d.index(b"\0", i)
        entries.append((i, d[i:j].decode("latin1")))
        i = j
    i += 1

anchors = {21: 1021, 53: 1052, 61: 1060, 99: 1098}
holes = [h for h in range(22, 53)
         if all((1000 + k - (1 if k > h else 0)) == v for k, v in anchors.items())]
print("name table: %d entries at %#x..%#x" % (len(entries), entries[0][0], entries[-1][0]))
print("holes consistent with the anchors:", holes, "(any single one gives the same ids)")
print()
for idx, (addr, name) in enumerate(entries):
    if filt and not filt.search(name):
        continue
    if idx >= 53:
        ids = "%d" % (999 + idx)
    elif idx > 21:
        ids = "%d or %d" % (999 + idx, 1000 + idx)
    else:
        ids = "%d" % (1000 + idx)
    print("  idx=%3d  id=%-9s  %#x  %s" % (idx, ids, addr, name))
