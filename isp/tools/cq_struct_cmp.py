#!/usr/bin/env python3
"""cq_struct_cmp.py —— 我方运行时 CQ（p_cqdump 日志）与厂商 fdump CQ 的结构对比。

用法:
    python3 tools/cq_struct_cmp.py [ours.log] [vendor.json]

ours.log   : 含 `RUBENS-KCQCQ M[i]/S[i] reg=<hex> cnt=<n> v=...` 行的内核日志
vendor.json: docs/hyperos_fdump_cq_<seq>.json（{main:[[i,reg,cnt,vals]], sub:[...]}）

输出: 每个 buffer 的描述符/字数、page3/page5 分布、寄存器集合差、我方自重叠、
      以及"同一 reg 同时出现在我方 MAIN 和 SUB"的双写清单。
纯 stdlib，退出码 0 表示结构落盘成功（不判好坏）。
"""
import json
import re
import sys

OURS = sys.argv[1] if len(sys.argv) > 1 else "logs/kmsg_cq1_dump.log"
VEND = sys.argv[2] if len(sys.argv) > 2 else "docs/hyperos_fdump_cq_4725.json"
PAGE5 = 0x50000

pat = re.compile(r"RUBENS-KCQCQ ([MS])\[(\d+)\] reg=([0-9a-f]+) cnt=(\d+)")


def parse_ours(path):
    seq = []
    for line in open(path, errors="replace"):
        m = pat.search(line)
        if m:
            seq.append((m.group(1), int(m.group(2)), int(m.group(3), 16), int(m.group(4))))
    frames, cur = [], []
    for t in seq:
        if t[0] == "M" and t[1] == 0 and cur:
            frames.append(cur)
            cur = []
        cur.append(t)
    if cur:
        frames.append(cur)
    # 取最长的一帧（最完整）
    best = max(frames, key=len)
    return ([ (r, c) for k, i, r, c in best if k == "M" ],
            [ (r, c) for k, i, r, c in best if k == "S" ])


def split_page(lst):
    return [x for x in lst if x[0] < PAGE5], [x for x in lst if x[0] >= PAGE5]


def overlaps(lst):
    """在同一 buffer 内，后一个描述符的 [reg, reg+cnt) 与前一个已覆盖区间相交的情况。"""
    out = []
    seen = []
    for reg, cnt in lst:
        for r2, c2 in seen:
            if reg < r2 + c2 and r2 < reg + cnt:
                out.append((reg, cnt, r2, c2))
        seen.append((reg, cnt))
    return out


def main():
    oM, oS = parse_ours(OURS)
    d = json.load(open(VEND))
    vM = [(x[1], x[2]) for x in d["main"]]
    vS = [(x[1], x[2]) for x in d["sub"]]
    print("== 规模 ==")
    for name, lst in (("ours MAIN", oM), ("vendor MAIN", vM),
                      ("ours SUB", oS), ("vendor SUB", vS)):
        p3, p5 = split_page(lst)
        print("%-12s descs=%3d  words=%4d  page3=%3d  page5=%3d"
              % (name, len(lst), sum(c for _, c in lst), len(p3), len(p5)))
    print()
    s_oM, s_oS = set(r for r, _ in oM), set(r for r, _ in oS)
    s_vM = set(r for r, _ in vM)
    vM3, vM5 = set(r for r, _ in split_page(vM)[0]), set(r for r, _ in split_page(vM)[1])
    print("== 集合差 ==")
    print("vendor MAIN page3 regs=%d: 在我们MAIN %d, 在我们SUB %d, 全无 %d"
          % (len(vM3), len(vM3 & s_oM), len(vM3 & s_oS), len(vM3 - s_oM - s_oS)))
    print("vendor MAIN page5 regs=%d: 在我们任何 buffer %d"
          % (len(vM5), len(vM5 & (s_oM | s_oS))))
    print("我方 MAIN 多出的 regs=%d: %s"
          % (len(s_oM - vM3), sorted(hex(x) for x in (s_oM - vM3))[:20]))
    print("我方 SUB  多出的 regs=%d: %s"
          % (len(s_oS - set(r for r, _ in vS)),
             sorted(hex(x) for x in (s_oS - set(r for r, _ in vS)))))
    print("vendor SUB 缺的 regs=%d: %s"
          % (len(set(r for r, _ in vS) - s_oS),
             sorted(hex(x) for x in (set(r for r, _ in vS) - s_oS))))
    print()
    dup = s_oM & s_oS
    print("== 双写（同一 reg 同时在我方 MAIN 与 SUB）%d 个 == %s"
          % (len(dup), sorted(hex(x) for x in dup)))
    print()
    ov = overlaps(oM)
    print("== 我方 MAIN 自重叠 %d 处 ==" % len(ov))
    for reg, cnt, r2, c2 in ov[:12]:
        print("  [0x%05x+%3d) 与 [0x%05x+%3d) 相交" % (reg, cnt, r2, c2))
    print()
    print("RESULT: ours=%d/%dw vendor=%d/%dw page5_missing=%d"
          % (len(oM) + len(oS), sum(c for _, c in oM + oS),
             len(vM) + len(vS), sum(c for _, c in vM + vS),
             len(vM5)))


if __name__ == "__main__":
    main()
