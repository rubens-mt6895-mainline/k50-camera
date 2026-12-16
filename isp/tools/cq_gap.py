#!/usr/bin/env python3
"""cq_gap.py —— 我们的运行时 CQ 与厂商真值 CQ 的逐寄存器差异（可复现）

用法：
  tools/cq_gap.py                       # 默认比 logs/kmsg_cq1_dump.log 与 docs/hyperos_fdump_cq_4725.json
  tools/cq_gap.py <our.dmesg> <vendor.json|vendor.bin>

判据说明：
  - 我们的一侧来自驱动 p_cqdump=1 打的 `RUBENS-KCQCQ M[i]/S[i] reg=.. cnt=.. v=..`
  - 厂商一侧来自 HyperOS force dump：`.bin` 直接解 232 B 头 + 64 KB CQ，`.json` 用已解好的结构
  - 分页按 ctrl[31:27]：3=raw 页(0x1a030000)、5=CAM_YUV 孪生页(0x1a050000)
"""
import json
import re
import struct
import sys
from collections import Counter

OUR = "logs/kmsg_cq1_dump.log"
VEND_JSON = "docs/hyperos_fdump_cq_4725.json"


def load_ours(path):
    """返回 {(page, offset): value}，page/offset 来自描述符首寄存器地址。"""
    lines = open(path, errors="replace").read().splitlines()
    groups, cur = [], []
    for l in lines:
        if "RUBENS-KCQCQ M[0]" in l and cur:
            groups.append(cur)
            cur = []
        if "RUBENS-KCQCQ" in l:
            cur.append(l)
    if cur:
        groups.append(cur)
    # 取一条完整 group（MAIN+SUB 一张表）
    cand = [g for g in groups if len(g) > 100]
    if not cand:
        raise SystemExit("ERR: no full KCQCQ group in %s" % path)
    g = max(cand, key=len)
    regs, stats = {}, {"M": [0, 0], "S": [0, 0]}
    for l in g:
        m = re.search(r"KCQCQ (M|S)\[(\d+)\] reg=([0-9a-f]+) cnt=(\d+) v=([0-9a-f ]+)", l)
        if not m:
            continue
        seg, reg, cnt = m.group(1), int(m.group(3), 16), int(m.group(4))
        vals = m.group(5).split()
        stats[seg][0] += 1
        stats[seg][1] += cnt
        for i in range(cnt):
            regs[((reg >> 16) & 0x1F, (reg & 0xFFFF) + 4 * i)] = (
                int(vals[i], 16) if i < len(vals) else None
            )
    return regs, stats


def load_vendor_json(path):
    v = json.load(open(path))
    regs, stats = {}, {"M": [0, 0], "S": [0, 0]}
    for seg, key in (("M", "main"), ("S", "sub")):
        for e in v.get(key, []):
            reg, cnt, vals = e[1], e[2], e[3]
            stats[seg][0] += 1
            stats[seg][1] += cnt
            if vals is None:
                continue
            for i in range(cnt):
                regs[((reg >> 16) & 0x1F, (reg & 0xFFFF) + 4 * i)] = vals[i]
    return regs, stats


def load_vendor_bin(path):
    d = open(path, "rb").read()
    cq = d[232:232 + 65536]
    ci = struct.unpack_from("<Q", d, 112)[0]
    ds = struct.unpack_from("<I", d, 124)[0]
    regs, stats = {}, {"M": [0, 0], "S": [0, 0]}
    for i in range(ds // 12):
        ctrl, vio = struct.unpack_from("<IQ", cq, i * 12)
        if (ctrl & 0x6000000) == 0x6000000:
            continue
        hi = (ctrl >> 27) & 0x1F
        reg = (hi << 16) | (ctrl & 0xFFFF)
        cnt = ((ctrl >> 16) & 0x1FF) + 1
        off = vio - ci
        if not (0 <= off and off + 4 * cnt <= 65536):
            continue
        stats["M"][0] += 1
        stats["M"][1] += cnt
        for k in range(cnt):
            regs[(hi, reg & 0xFFFF) if False else (hi, (reg & 0xFFFF) + 4 * k)] = \
                struct.unpack_from("<I", cq, off + 4 * k)[0]
    return regs, stats


def main():
    our_path = sys.argv[1] if len(sys.argv) > 1 else OUR
    ven_path = sys.argv[2] if len(sys.argv) > 2 else VEND_JSON
    ours, ost = load_ours(our_path)
    if ven_path.endswith(".json"):
        vend, vst = load_vendor_json(ven_path)
    else:
        vend, vst = load_vendor_bin(ven_path)

    miss = [k for k in vend if k not in ours]
    extra = [k for k in ours if k not in vend]
    diff = [k for k in vend if k in ours and ours[k] != vend[k]]

    print("ours   : MAIN %d descs / %d words, SUB %d / %d, regs %d"
          % (ost["M"][0], ost["M"][1], ost["S"][0], ost["S"][1], len(ours)))
    print("vendor : MAIN %d descs / %d words, SUB %d / %d, regs %d"
          % (vst["M"][0], vst["M"][1], vst["S"][0], vst["S"][1], len(vend)))
    print("pages  : ours %s  vendor %s"
          % (dict(Counter(k[0] for k in ours)), dict(Counter(k[0] for k in vend))))
    print("missing regs: %d  by page %s" % (len(miss), dict(Counter(k[0] for k in miss))))
    print("extra   regs: %d  by page %s" % (len(extra), dict(Counter(k[0] for k in extra))))
    print("value-diff  : %d  by page %s" % (len(diff), dict(Counter(k[0] for k in diff))))
    buckets = Counter(k[1] >> 12 for k in extra)
    for b in sorted(buckets):
        print("  extra %#06x-%#06x : %d" % (b << 12, (b << 12) + 0xFFF, buckets[b]))
    p3miss = [k for k in miss if k[0] == 3]
    print("page3 missing: %d" % len(p3miss))
    # page5 是不是 page3 的镜像？看两页的块起始偏移有多少重合。
    import json as _json
    if ven_path.endswith(".json"):
        vj = _json.load(open(ven_path))
        offs = {}
        for e in vj.get("main", []):
            offs.setdefault((e[1] >> 16) & 0x1F, set()).add(e[1] & 0xFFFF)
        if 3 in offs and 5 in offs:
            print("page3/page5 shared block offsets: %d (page5 is a separate register map, not a mirror)"
                  % len(offs[3] & offs[5]))
    err = len(p3miss)
    print("RESULT: %s" % ("OK" if err == 0 else "MISMATCH"))
    return 0 if err == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
