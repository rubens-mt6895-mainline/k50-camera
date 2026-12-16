#!/usr/bin/env python3
"""batch_summary.py —— 把一批 kmsg 日志按 boot 汇总成 good/degraded/bad 与满帧率。

用法：
  tools/batch_summary.py logs/kmsg_m6on*.log logs/kmsg_m6off*.log
  tools/batch_summary.py --glob 'logs/kmsg_m6on*.log'
判据沿用 tools/kmsg_classify.py（irq_type bit3 = FRAME_DONE：n9>=5 good / 1..4 degraded / 0 bad）。
帧数从同名 dmesg_*.log 里的 `captured N/M` 行取。
"""
import glob
import re
import subprocess
import sys

ROOT = "."


def classify(path):
    out = subprocess.run([sys.executable, "tools/kmsg_classify.py", path],
                         capture_output=True, text=True).stdout
    m = re.search(r"verdict=(\w+) n9=(\d+) n4=(\d+) n2=(\d+)", out)
    if not m:
        return None
    return m.group(1), int(m.group(2)), int(m.group(3)), int(m.group(4))


CAPTURED = {}


def load_captured(outfile):
    """从批量脚本的 stdout 里取 tag -> (captured, wanted)。"""
    tag = None
    for line in open(outfile, errors="replace"):
        m = re.match(r"###### (\S+)", line)
        if m:
            tag = m.group(1)
            continue
        m = re.search(r"captured (\d+)/(\d+)", line)
        if m and tag:
            CAPTURED[tag] = (int(m.group(1)), int(m.group(2)))


def frames(path):
    name = path.split("/")[-1]
    if name.startswith("kmsg_"):
        tag = name[5:-4]
        if tag in CAPTURED:
            return CAPTURED[tag]
    d = path.replace("kmsg_", "dmesg_")
    try:
        txt = open(d, errors="replace").read()
    except OSError:
        return None
    m = re.search(r"captured (\d+)/(\d+)", txt)
    return (int(m.group(1)), int(m.group(2))) if m else None


def main():
    paths = []
    for a in sys.argv[1:]:
        if a.startswith("--out="):
            load_captured(a.split("=", 1)[1])
            continue
        if a.startswith("--glob="):
            paths += sorted(glob.glob(a.split("=", 1)[1]))
        else:
            paths.append(a)
    if not paths:
        paths = sorted(glob.glob("logs/kmsg_m6on*.log") + glob.glob("logs/kmsg_m6off*.log"))
    rows = []
    for p in paths:
        c = classify(p)
        f = frames(p)
        if not c:
            continue
        rows.append((p.split("/")[-1], c[0], c[1], f))
    if not rows:
        print("ERR: no logs")
        return 2
    print("%-26s %-9s %5s %8s" % ("boot", "verdict", "n9", "frames"))
    for name, v, n9, f in rows:
        print("%-26s %-9s %5d %8s" % (name, v, n9,
                                      "%d/%d" % f if f else "-"))
    tot = len(rows)
    good = sum(1 for r in rows if r[1] == "good")
    full = sum(1 for r in rows if r[3] and r[3][0] == r[3][1])
    ge18 = sum(1 for r in rows if r[3] and r[3][0] >= 18)
    print("\nboots=%d good=%d degraded=%d bad=%d | >=18 frames=%d full=%d"
          % (tot, good,
             sum(1 for r in rows if r[1] == "degraded"),
             sum(1 for r in rows if r[1] == "bad"), ge18, full))
    print("RESULT: good_rate=%d/%d full_rate=%d/%d" % (good, tot, full, tot))
    return 0


if __name__ == "__main__":
    sys.exit(main())
