#!/usr/bin/env python3
"""Coverage of the 20 per-frame-live DMA base words (vendor CQ) by our composer.

Why: the vendor rewrites exactly 22 value words every frame -- 20 MAIN DMA
bases (only word 0 of each block) plus SUB 0x4980/0x4994 (see
tools/sub_map.py).  Anything the vendor re-points every frame is a *destination
buffer*; if our composer leaves the vendor's snapshot value in place, the DMA
engine fetches/stores into an IOVA that belongs to the vendor's process, which
in our IOMMU is either unmapped (fault) or points at somebody else's buffer
(silent corruption).

For each of the 20 blocks this tool prints:
  vendor constant   -- what the captured template holds (a foreign IOVA!)
  our write sites   -- every port source line that mentions the offset
  gate              -- parameter that decides whether we emit it, and its default
  verdict           -- OWN-BUFFER / FOREIGN-CONST / NEVER-WRITTEN

Usage:
  ./live_base_coverage.py            # table
  ./live_base_coverage.py --md FILE  # markdown report
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
TPL = os.path.join(ROOT, "logs", "hyperos", "tables", "cq_template.txt")
SRC = os.path.join(ROOT, "out", "isp_port", "drivers", "media", "platform",
                   "mtk-isp", "camsys", "isp7_1", "cam", "mtk_cam-raw.c")

# page, offset, name  (from tools/sub_map.py's live diff, 4473 vs 4475)
LIVE = [
    (3, 0x45D0, "LSCI_R1"), (3, 0x4880, "IMGO_R1"), (3, 0x49E0, "AAHO_R1"),
    (3, 0x4B40, "TNCSBO_R1"), (3, 0x4BF0, "AFO_R1"), (3, 0x4CA0, "TSFSO_R1"),
    (3, 0x4CE0, "LTMSO_R1"), (3, 0x4D20, "FLKO_R1"), (3, 0x4DE0, "TSFSO_R2"),
    (5, 0x4200, "YUVO_R1"), (5, 0x42B0, "YUVBO_R1"), (5, 0x44C0, "YUVO_R3"),
    (5, 0x4570, "YUVBO_R3"), (5, 0x4780, "YUVO_R2"), (5, 0x47C0, "YUVBO_R2"),
    (5, 0x4880, "IMGO_R1"), (5, 0x48C0, "RZH1N2TBO_R1"),
    (5, 0x4900, "RZH1N2TO_R2"), (5, 0x4A40, "AAO_R1"), (5, 0x4BC0, "TNCSYO_R1"),
]

# offset -> (verdict, gate, note).  Verdicts are read off the port source:
#   OWN  = the composer writes our own buffer address (stats scratch / IMGO frame)
#   CONST= the composer emits the vendor snapshot value (foreign IOVA)
#   NONE = nothing in the default path writes it
GATE = {
    (3, 0x45D0): ("CONST", "p_vendor_cq=0 / p_lsci_dma=0",
             "只在 p_vendor_cq=1 时由 rubens_vcq_tbl 复刻，payload 首字就是厂商 IOVA 0x3cc6107ec"),
    (3, 0x4880): ("OWN", "p_imgo=0（需开）", "rubens_fill_imgo_regs(main_buf->daddr)"),
    (5, 0x4880): ("NONE", "p_yuv_main=0", "我方 SUB 的 IMGO 写入用的是 raw_base（p3），不是 yuv_base"),
    (3, 0x49E0): ("OWN", "always", "RUBENS_STAT_BASE(0x49e0, RUBENS_ST_AAHO)"),
    (3, 0x4B40): ("OWN", "always", "RUBENS_STAT_BASE(0x4b40, RUBENS_ST_TNCSBO)"),
    (3, 0x4BF0): ("OWN", "always", "RUBENS_STAT_BASE(0x4bf0, RUBENS_ST_AFO)"),
    (3, 0x4CA0): ("OWN", "always", "RUBENS_STAT_BASE(0x4ca0, RUBENS_ST_TSFSO1)"),
    (3, 0x4CE0): ("OWN", "always", "RUBENS_STAT_BASE(0x4ce0, RUBENS_ST_LTMSO)"),
    (3, 0x4D20): ("OWN", "always", "RUBENS_STAT_BASE(0x4d20, RUBENS_ST_FLKO)"),
    (3, 0x4DE0): ("OWN", "always", "RUBENS_STAT_BASE(0x4de0, RUBENS_ST_TSFSO2)；"
                              "vcq 表里也有常量 0x3e5d03d28，但 p_vendor_cq 关闭时不发"),
    (5, 0x4200): ("NONE", "p_yuv_main=0", "p5 整页默认不发"),
    (5, 0x42B0): ("NONE", "p_yuv_main=0", "p5 整页默认不发"),
    (5, 0x44C0): ("NONE", "p_yuv_main=0", "p5 整页默认不发"),
    (5, 0x4570): ("NONE", "p_yuv_main=0", "p5 整页默认不发"),
    (5, 0x4780): ("NONE", "p_yuv_main=0", "p5 整页默认不发"),
    (5, 0x47C0): ("NONE", "p_yuv_main=0", "p5 整页默认不发"),
    (5, 0x4A40): ("NONE", "p_yuv_main=0", "p5 整页默认不发"),
    (5, 0x4BC0): ("NONE", "p_yuv_main=0", "p5 整页默认不发"),
    (5, 0x48C0): ("NONE", "p_yuv_main=0", "p5 整页默认不发"),
    (5, 0x4900): ("NONE", "p_yuv_main=0", "p5 整页默认不发"),
}


def template_words():
    out = {}
    for line in open(TPL, encoding="utf-8"):
        m = re.match(r"(\d+)\s+p(\d)\s+([0-9a-f]{4})\s+cnt=\s*(\d+)\s+"
                     r"val=0x[0-9a-f]+\s*:\s*(.*)$", line.strip())
        if m:
            out[(int(m.group(2)), int(m.group(3), 16))] = \
                [int(w, 16) for w in m.group(5).split()]
    return out


def source_sites():
    hits = {}
    for i, line in enumerate(open(SRC, encoding="utf-8", errors="replace"), 1):
        for mo in re.finditer(r"0x([0-9a-fA-F]{4})\b", line):
            off = int(mo.group(1), 16)
            hits.setdefault(off, []).append(i)
    return hits


def report_md():
    tw = template_words()
    sites = source_sites()
    L = ["# 20 个“每帧 live”DMA 基址：我方覆盖情况", "",
         "生成：`tools/live_base_coverage.py --md`。",
         "live 集合来自 `dump_4473` / `dump_4475` 逐字 diff（第 0 字变化 = 厂商每帧重指）。", "",
         "| 页 | 偏移 | 名称 | 厂商常量（首字） | 我方判定 | 门控参数 | 源码提及行 |",
         "|---|---|---|---|---|---|---|"]
    for page, off, name in LIVE:
        w = tw.get((page, off)) or []
        const = ("%08x %08x" % (w[0], w[1]) if len(w) > 1 else
                 ("%08x" % w[0] if w else "—"))
        verdict, gate, _ = GATE.get((page, off), ("?", "?", ""))
        sl = ", ".join(str(x) for x in sites.get(off, [])[:4]) or "—"
        L.append("| p%d | %04x | %s | `%s` | %s | %s | %s |"
                 % (page, off, name, const,
                    {"OWN": "自有缓冲", "CONST": "**厂商常量**",
                     "NONE": "从不写"}.get(verdict, verdict), gate, sl))
    L += ["", "## 判读", "",
          "* 9 个 p3 live 块里，8 个由我们写自有缓冲（IMGO 帧缓冲 + 7 块统计 scratch）；",
          "  `0x45d0 LSCI_R1` 只有 `p_vendor_cq=1` 时才会写，而那份 payload 的首字就是厂商的 IOVA — **绝不能开那个开关去抓图**。",
          "* 11 个 p5 live 块（整片 CAM_YUV 输出）默认一个都不写；因为 p5 也没使能（`p_yuv_ctlen` 默认关），",
          "  暂无实际风险，但一旦开始写 p5 就必须同时给这 11 个基址分配缓冲。",
          "* 厂商每帧都重指这 20 个字，说明它们是**每帧的目的缓冲区**；我们只覆盖 8 个，其余靠“不使能那个引擎”来规避。", "",
          "## 复现", "", "```bash", "tools/live_base_coverage.py", "tools/sub_map.py",
          "tools/cq_decode.py diff logs/hyperos/dump_4473.bin logs/hyperos/dump_4475.bin", "```", ""]
    return "\n".join(L)


def main():
    if "--md" in sys.argv:
        p = sys.argv[sys.argv.index("--md") + 1]
        open(p, "w", encoding="utf-8").write(report_md())
        print("wrote %s" % p)
        return
    tw = template_words()
    print("%-4s %-6s %-12s %-20s %-6s %s" % ("pg", "off", "name", "vendor const",
                                             "ours", "gate"))
    for page, off, name in LIVE:
        w = tw.get((page, off)) or []
        const = ("%08x %08x" % (w[0], w[1]) if len(w) > 1 else
                 ("%08x" % w[0] if w else "—"))
        verdict, gate, _ = GATE.get((page, off), ("?", "?", ""))
        print("p%-3d %-6s %-12s %-20s %-6s %s"
              % (page, "%04x" % off, name, const, verdict, gate))


if __name__ == "__main__":
    main()
