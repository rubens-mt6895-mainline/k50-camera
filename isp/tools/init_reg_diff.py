#!/usr/bin/env python3
"""Register-level init/stream state diff: vendor rubens raw driver vs our port.

The per-frame CQ tables only cover what happens *per frame*.  The engines'
starting state comes from the driver's one-shot code (initialize / reset /
stream_on / stop / ctx_stream_on).  If we never write a register the vendor
writes there, the block keeps its power-on value and the per-frame CQ either
fails to latch or latches a stale value -- exactly the "module ready but never
requests data" signature seen on device.

This tool extracts every `writel*(value, base + REG_...)` from both trees,
per enclosing function, and reports:
  * registers both write, with differing values
  * registers only the vendor writes
  * registers only we write

Usage:
  ./init_reg_diff.py                 # summary
  ./init_reg_diff.py --md FILE       # markdown report
  ./init_reg_diff.py --only-init     # restrict to init-ish functions
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
VENDOR = os.path.join(ROOT, "isp_reverse", "dl", "xiaomi-rubens-s-oss",
                      "drivers", "media", "platform", "mtk-isp", "camsys",
                      "isp7_1", "cam", "mtk_cam-raw.c")
OURS = os.path.join(ROOT, "out", "isp_port", "drivers", "media", "platform",
                    "mtk-isp", "camsys", "isp7_1", "cam", "mtk_cam-raw.c")

INITISH = ("initialize", "reset", "stream_on", "stop", "ctx_stream_on",
           "raw_frame_start", "enable_irq", "hw_config")

WRITE = re.compile(r"writel(?:_relaxed)?\s*\(\s*(.+?)\s*,\s*[^;]*?"
                   r"(?:base|base_inner|yuv_base|cam->base)\s*\+\s*"
                   r"([A-Za-z_][A-Za-z0-9_]*)\s*\)\s*;")
FUNC = re.compile(r"^(?:static\s+)?[A-Za-z_][\w \t\*]*?\b(\w+)\s*\([^;]*$")


def enclosing(lines, idx):
    for i in range(idx, -1, -1):
        m = FUNC.match(lines[i])
        if m and lines[i] and not lines[i].lstrip().startswith("*"):
            return m.group(1)
    return "?"


def scan(path):
    lines = open(path, encoding="utf-8", errors="replace").read().splitlines()
    hits = []
    for i, line in enumerate(lines):
        for m in WRITE.finditer(line):
            hits.append({"func": enclosing(lines, i), "value": m.group(1).strip(),
                         "reg": m.group(2), "line": i + 1})
    return hits


def norm(v):
    v = re.sub(r"\s+", "", v)
    return v


def build(hits):
    out = {}
    for h in hits:
        out.setdefault(h["reg"], []).append(h)
    return out


def referenced(path):
    """我方源码里出现过的寄存器名（含表驱动/只读），用于区分“完全没提”与“不是直接写”。"""
    txt = open(path, encoding="utf-8", errors="replace").read()
    return set(re.findall(r"\bREG_[A-Z0-9_]+\b", txt))


def report_md():
    v = build(scan(VENDOR))
    o = build(scan(OURS))
    oref = referenced(OURS)
    vset, oset = set(v), set(o)
    only_v = sorted(r for r in (vset - oset) if r not in oref)
    mentioned = sorted(r for r in (vset - oset) if r in oref)
    only_o = sorted(oset - vset)
    both = sorted(vset & oset)
    L = ["# 初始化/流控寄存器写点对账：厂商 vs 我方端口", "",
         "生成：`tools/init_reg_diff.py --md`。只统计 `writel*(v, base + REG_*)` 形式的直接写；",
         "CQ 描述符里间接写的寄存器不在本表（见 `docs/VENDOR_CQ_SPEC_20261123.json`）。", "",
         "## 统计", "",
         "| 项 | 数量 |", "|---|---|",
         "| 厂商写到的寄存器 | %d |" % len(vset),
         "| 我方写到的寄存器 | %d |" % len(oset),
         "| 双方都写 | %d |" % len(both),
         "| **只厂商写、我方源码里根本没提** | %d |" % len(only_v),
         "| 只厂商“直接写”，但我方以表驱动/只读方式提到 | %d |" % len(mentioned),
         "| 只我方写 | %d |" % len(only_o), "",
         "## 只厂商写、我方完全不写的寄存器", "",
         "| 寄存器 | 厂商值 | 厂商函数 | 厂商行 |", "|---|---|---|---|"]
    for r in only_v:
        h = v[r][0]
        L.append("| `%s` | `%s` | %s | %d |" % (r, norm(h["value"]), h["func"], h["line"]))
    L += ["", "## 厂商直接写、我方仅在表/读取里提到（不是缺失，但写点形态不同）", "",
          "| 寄存器 | 厂商值 | 厂商函数 | 厂商行 |", "|---|---|---|---|"]
    for r in mentioned:
        h = v[r][0]
        L.append("| `%s` | `%s` | %s | %d |" % (r, norm(h["value"])[:40], h["func"], h["line"]))
    L += ["", "## 双方都写但值不同", "",
          "| 寄存器 | 厂商值 | 我方值 |", "|---|---|---|"]
    for r in both:
        vv = {norm(h["value"]) for h in v[r]}
        oo = {norm(h["value"]) for h in o[r]}
        if vv != oo:
            L.append("| `%s` | `%s` | `%s` |"
                     % (r, " / ".join(sorted(vv))[:90], " / ".join(sorted(oo))[:90]))
    L += ["", "## 只我方写（可能是端口新增的调试/补偿写点）", "",
          "| 寄存器 | 我方值 | 我方函数 | 我方行 |", "|---|---|---|---|"]
    for r in only_o[:60]:
        h = o[r][0]
        L.append("| `%s` | `%s` | %s | %d |" % (r, norm(h["value"])[:60], h["func"], h["line"]))
    L += ["", "## 复现", "", "```bash", "tools/init_reg_diff.py", "```", ""]
    return "\n".join(L), only_v, only_o, both


def main():
    if "--md" in sys.argv:
        p = sys.argv[sys.argv.index("--md") + 1]
        txt, only_v, only_o, both = report_md()
        open(p, "w", encoding="utf-8").write(txt)
        print("wrote %s  (only-vendor %d, only-ours %d, both %d)"
              % (p, len(only_v), len(only_o), len(both)))
        return
    txt, only_v, only_o, both = report_md()
    print("only-vendor:", len(only_v), " only-ours:", len(only_o), " both:", len(both))
    print("--- only vendor ---")
    for r in only_v[:40]:
        print("  ", r)


if __name__ == "__main__":
    main()
