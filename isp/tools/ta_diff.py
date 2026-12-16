#!/usr/bin/env python3
"""Byte-diff the two candidate goodix TA images and dump the patch sites."""
import hashlib
import sys

A = r"D:\K50-Debian\refs\goodixfp.ta.tampered.bak"      # sha256 D6F2E4A4...
B = r"D:\K50-Debian\refs\goodixfp.ta"                    # sha256 5ABC45ED... (deployed)

a = open(A, "rb").read()
b = open(B, "rb").read()
print("sizes", len(a), len(b))
print("A sha256", hashlib.sha256(a).hexdigest())
print("B sha256", hashlib.sha256(b).hexdigest())

diffs = []
for i in range(min(len(a), len(b))):
    if a[i] != b[i]:
        diffs.append(i)
print("diff byte count:", len(diffs))
runs = []
for i in diffs:
    if runs and i == runs[-1][1] + 1:
        runs[-1][1] = i
    else:
        runs.append([i, i])
print("diff runs:", len(runs))
for s, e in runs:
    print(f"  0x{s:06x}-0x{e:06x}  ({e-s+1} bytes)")
    print(f"    A: {a[s:e+1].hex(' ')}")
    print(f"    B: {b[s:e+1].hex(' ')}")

SITES = {
    "0x41afd0 fingerlist stub": 0x41afd0,
    "0x41afd8 [v70 inject]": 0x41afd8,
    "0x41b44c/0x41b448 caller": 0x41b448,
    "0x43c8d0 sizeof_finger_template": 0x43c8d0,
    "0x43c900 [v66 NOP]": 0x43c900,
    "0x43c904 real impl?": 0x43c904,
    "0x43c480 encode_finger_template": 0x43c480,
    "0x8e90": 0x8e90,
    "0x1ab84": 0x1ab84,
    "0x1b44c": 0x1b44c,
}
print("\n--- site dumps (8 words each) ---")
for name, off in SITES.items():
    sa = a[off:off + 32]
    sb = b[off:off + 32]
    same = "SAME" if sa == sb else "DIFF"
    print(f"{name} [{same}]")
    print(f"    A: {sa.hex(' ')}")
    print(f"    B: {sb.hex(' ')}")
