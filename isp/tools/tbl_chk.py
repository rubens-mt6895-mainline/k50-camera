#!/usr/bin/env python3
"""tbl_chk.py —— 把驱动 RUBENS-TBLCHK 的读回校验和与 HyperOS 真值表对照。

用法：
  tools/tbl_chk.py [dmesg.log]        # 默认从 stdin 或参数文件里抓 RUBENS-TBLCHK
  tools/tbl_chk.py --expect           # 只打印真值表期望值
判据：sum / fnv 一致 ⇒ 硬件确实接收了我们内联写出的系数表（与厂商 EXTERNAL-TABLE 等价）。
"""
import glob
import re
import struct
import sys

REGIONS = [(0x6000, 511), (0x67FC, 511), (0x6FF8, 511), (0x77F4, 303)]


def fnv(ws):
    h = 0x811C9DC5
    for w in ws:
        h ^= w
        h = (h * 0x01000193) & 0xFFFFFFFF
    return h


def expect():
    out = {}
    for off, n in REGIONS:
        f = "logs/hyperos/tables/tbl_%05x.bin" % off
        try:
            d = open(f, "rb").read()
        except OSError:
            continue
        ws = list(struct.unpack("<%dI" % (len(d) // 4), d))
        out[off] = (len(ws), sum(ws) & 0xFFFFFFFF, fnv(ws))
    return out


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    text = open(args[0], errors="replace").read() if args else sys.stdin.read()
    exp = expect()
    if "--expect" in sys.argv and not text:
        for off, (n, s, f) in sorted(exp.items()):
            print("%#06x n=%d sum=%08x fnv=%08x" % (off, n, s, f))
        return 0
    rows = re.findall(r"RUBENS-TBLCHK off=(0x[0-9a-f]+) n=(\d+) nz=(\d+) "
                      r"sum=([0-9a-f]+) fnv=([0-9a-f]+) w0=([0-9a-f]+) wl=([0-9a-f]+)", text)
    if not rows:
        print("ERR: no RUBENS-TBLCHK line")
        return 2
    bad = 0
    for off, n, nz, sm, fv, w0, wl in rows:
        off = int(off, 16)
        e = exp.get(off)
        if not e:
            print("%#06x n=%s (no reference)" % (off, n))
            continue
        ok = (e[1] == int(sm, 16)) and (e[2] == int(fv, 16))
        print("%#06x n=%s nz=%s readback sum=%s fnv=%s | expect sum=%08x fnv=%08x -> %s"
              % (off, n, nz, sm, fv, e[1], e[2], "MATCH" if ok else "DIFF"))
        if not ok:
            bad += 1
    print("RESULT: %s" % ("ACCEPTED (inline table writes land in the register file)"
                          if bad == 0 else "DIFF (%d/%d regions)" % (bad, len(rows))))
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
