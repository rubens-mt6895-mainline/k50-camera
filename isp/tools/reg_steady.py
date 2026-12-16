#!/usr/bin/env python3
"""Steady-state expectation table for the registers that decide "does a frame run".

Offline answer to: *after the CQ has been applied and the SCQ period has elapsed,
what should each control register read, who wrote it last, and how does the vendor
differ?*  The device-side check then becomes a pure comparison against this table.

For every register in the watch list the tool prints, in execution order:
  1. direct `writel*(v, base + REG)` sites in our driver (function + line)
  2. entries in our CQ tables (main/sub) that carry the offset
  3. the vendor's value from docs/VENDOR_CQ_SPEC_20261123.json (MAIN / SUB)

Usage: ./reg_steady.py [--md FILE]
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CAM = os.path.join(ROOT, "out", "isp_port", "drivers", "media", "platform",
                   "mtk-isp", "camsys", "isp7_1", "cam")
RAW = os.path.join(CAM, "mtk_cam-raw.c")
SPEC = os.path.join(ROOT, "docs", "VENDOR_CQ_SPEC_20261123.json")

# (offset, name, why it matters)
WATCH = [
    (0x0000, "REG_CTL_EN", "总使能/子模块组；厂商 0x00016015"),
    (0x0010, "REG_CTL_MOD5_EN", "输出 DMA 使能；厂商 0x7ff（实测已 latch）"),
    (0x0014, "REG_CTL_MOD6_EN", "输入 DMA 使能；厂商 0x08(ULC)，实测读回 0"),
    (0x0060, "REG_CTL_MISC", "DB_EN/DB_LOAD_FORCE；厂商每帧 17 字"),
    (0x00a4, "REG_CAMCTL_FBC_RCNT_INC", "IMGO 缓冲额度；厂商 0x7f9"),
    (0x00b0, "REG_CTL_START", "启动脉冲；厂商 apply_cq trigger 时写 CQ_THR0_START"),
    (0x00c8, "REG_CTL_SW_PASS1_DONE", "SW_DONE_SAMPLE_EN；厂商不在 CQ 里写"),
    (0x00cc, "REG_CTL_SW_SUB_CTL", "SUB 控制；厂商 SUB 常量块"),
    (0x0100, "REG_CTL_RAW_INT_EN", "PASS1_DONE 中断；MAIN 开 / SUB 清"),
    (0x0150, "REG_CTL_RAW_INT6_EN", "CQ_THR0_DONE 中断使能；厂商 isr 里写 1"),
    (0x0160, "REG_CTL_RAW_INT7_EN", "INT7；厂商写 BIT(10)"),
    (0x0400, "REG_CQ_EN", "CQ/SCQ 总开关"),
    (0x0410, "REG_CQ_THR0_CTL", "CQ 线程模式；厂商 IMMEDIATE|EN"),
    (0x0494, None, None),  # placeholder, replaced below
]
WATCH = [w for w in WATCH if w[1]]

WRITE = re.compile(r"writel(?:_relaxed)?\s*\(\s*(.+?)\s*,\s*[^;]*?"
                   r"(?:base|base_inner|yuv_base|cam->base)\s*\+\s*"
                   r"([A-Za-z_][A-Za-z0-9_]*)\s*\)\s*;")
FUNC = re.compile(r"^(?:static\s+)?[A-Za-z_][\w \t\*]*?\b(\w+)\s*\([^;]*$")
TBLENTRY = re.compile(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,")


def enclosing(lines, idx):
    for i in range(idx, -1, -1):
        if FUNC.match(lines[i] or ""):
            return FUNC.match(lines[i]).group(1)
    return "?"


def direct_sites():
    lines = open(RAW, encoding="utf-8", errors="replace").read().splitlines()
    out = []
    for i, line in enumerate(lines):
        for m in WRITE.finditer(line):
            out.append((m.group(2), m.group(1).strip(), enclosing(lines, i), i + 1))
    return out


def cq_entries():
    """Our CQ tables: any `{0xOFF, cnt, idx}` literal in the cam headers."""
    hits = []
    for fn in sorted(os.listdir(CAM)):
        if not fn.endswith(".h"):
            continue
        path = os.path.join(CAM, fn)
        for ln, line in enumerate(open(path, encoding="utf-8", errors="replace"), 1):
            for m in TBLENTRY.finditer(line):
                hits.append((int(m.group(1), 16), int(m.group(2)), fn, ln))
    return hits


def vendor_vals():
    d = json.load(open(SPEC, encoding="utf-8"))
    out = {}
    for b in d["blocks"]:
        out.setdefault((b["thread"], b["offset"]), b)
    return out


def build_md():
    ds = direct_sites()
    cq = cq_entries()
    vv = vendor_vals()
    L = ["# 稳态寄存器期望值表（离线合成）", "",
         "生成：`tools/reg_steady.py --md`。目的：设备回来后不必再猜，逐寄存器对照即可。",
         "顺序列 = 我方代码里的三类写点（直接 writel / CQ 表项 / 参数开关），",
         "**最后生效者由执行时序决定**，本表按「stream_on 直接写 → CQ MAIN → CQ SUB（每 SCQ period）→ rearm 收尾」排列。", ""]
    for off, name, why in WATCH:
        L.append("## `%s` (0x%04x) — %s" % (name, off, why))
        vm = vv.get(("MAIN", off))
        vs = vv.get(("SUB", off))
        for tag, v in (("MAIN", vm), ("SUB", vs)):
            if v:
                vals = ", ".join("0x%08x" % x for x in v["values"][:8])
                more = "" if len(v["values"]) <= 8 else " …(%d 字)" % len(v["values"])
                L.append("* 厂商 %s: `%s`%s  名称 `%s`  live=%s"
                         % (tag, vals, more, v["name"], v["live"]))
        sites = [s for s in ds if s[0] == name]
        if not sites:
            L.append("* 我方：**无直接 writel**")
        for reg, val, func, ln in sites:
            L.append("* 我方 writel `%s` ← `%s` (%s:%d)" % (reg, val, func, ln))
        # 一个 {off,cnt} 表项覆盖 off .. off+4*(cnt-1)
        ents = [e for e in cq if e[0] <= off < e[0] + 4 * e[1]]
        if ents:
            L.append("* 我方 CQ 表项（覆盖该偏移）：%s"
                     % ", ".join("%s:{0x%04x,cnt=%d}" % (f, o, c) for o, c, f, _ in ents))
        else:
            L.append("* 我方 CQ 表项：无")
        L.append("")
    L += ["## 复现", "", "```bash", "tools/reg_steady.py --md docs/REG_STEADY_STATE_20261123.md", "```", ""]
    return "\n".join(L)


def main():
    if "--md" in sys.argv:
        p = sys.argv[sys.argv.index("--md") + 1]
        open(p, "w", encoding="utf-8").write(build_md())
        print("wrote", p)
        return
    txt = build_md()
    print("\n".join(txt.splitlines()[:60]))


if __name__ == "__main__":
    main()
