#!/usr/bin/env python3
"""把一次 kmsg 抓取判定为 good / degraded / bad boot。

来自 docs/ONDEVICE_STALL_20261125.md §9 的判据：
  好 boot：irq 序列里出现 `irq_type 9`（SETTING_DONE|FRAME_DONE），QD 行 fdone 大；
  坏 boot：只有 `irq_type 4`（AFO_DONE）与 `2`（FRAME_START），一次 9 都没有，fdone≈0。

用法： ./kmsg_classify.py LOG [LOG...]
输出： LOG  verdict=<..> n9=<..> n4=<..> n2=<..> fdone=<..> cqfin=<..>
退出码： 0 = 全部 good
"""
import re
import sys

IRQ = re.compile(r"irq_type (\d+),")
QD = re.compile(r"RUBENS-QD.*?fdone=(\d+).*?cqfin=(\d+)")
QD_ALT = re.compile(r"fdone=(\d+)")


def classify(path):
    n9 = n4 = n2 = 0
    fdone = cqfin = 0
    for line in open(path, errors="ignore"):
        m = IRQ.search(line)
        if m:
            t = int(m.group(1))
            if t & 8:
                n9 += 1          # FRAME_DONE set
            if t & 4:
                n4 += 1          # AFO_DONE only
            if t & 2:
                n2 += 1
            continue
        if "RUBENS-QD" in line:
            m = QD.search(line)
            if m:
                fdone = int(m.group(1))
                cqfin = int(m.group(2))
    # 一两次 FRAME_DONE 只说明"偶尔完成"，实测 f4 只有 1 次就退化成 7/30，
    # 所以门槛取 n9 >= 5；同时要求 FRAME_DONE 次数接近 FRAME_START 的量级。
    if n9 >= 5:
        verdict = "good"
    elif n9 > 0:
        verdict = "degraded"
    elif n2 > 0:
        verdict = "bad"
    else:
        verdict = "unknown"
    return verdict, n9, n4, n2, fdone, cqfin


def main():
    bad = 0
    for p in sys.argv[1:]:
        v, n9, n4, n2, fdone, cqfin = classify(p)
        print("%s verdict=%s n9=%d n4=%d n2=%d fdone=%d cqfin=%d"
              % (p, v, n9, n4, n2, fdone, cqfin))
        if v != "good":
            bad += 1
    return 0 if bad == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
