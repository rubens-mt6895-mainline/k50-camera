#!/usr/bin/env python3
"""Resolve every vendor CQ table offset to its canonical register name.

Source of truth: the vendor OSS header
  isp_reverse/dl/xiaomi-rubens-s-oss/drivers/media/platform/mtk-isp/
      camsys/isp7_1/cam/mtk_cam-regs.h
Its defines are grouped by comment blocks that name the CAMSYS instance
(`/* CAMSYS_RAW 0x1a03 */`, `/* CAMSYS_YUV 0x1a05 */`, ...), which is exactly
what we need because the same numeric offset means different things on the raw
page and on the CAM_YUV twin page (0x4880 = IMGO_R1 on raw, RZH1N2TO_R1 on yuv;
0x4a40 = AAO_R1 on raw, DRZS4NO_R3 on yuv; 0x4780 = AAI_R1 on raw, YUVO_R2 on yuv).

Words inside a DMA block are named through DMA_OFFSET_CON0..CON4 / ERR_STAT
(offsets 0x20..0x34 relative to the block base), and the FBC register arrays
through FBC_R1A_BASE(0x2c00) / FBC_R2A_BASE(0x3780) + REG_FBC_CTL1/2.

Usage:
  ./reg_names.py              # table of the vendor template (p3 + p5)
  ./reg_names.py --md FILE    # markdown report
  ./reg_names.py --offset 4968 --page 3
"""
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
HDRS = [os.path.join(ROOT, "isp_reverse", "dl", t, "drivers", "media",
                     "platform", "mtk-isp", "camsys", "isp7_1", "cam",
                     "mtk_cam-regs.h")
        for t in ("xiaomi-rubens-s-oss", "mt6895-linux-dbf9962b", "kde-isp/tree")]
YUVISH = ("YUV", "RZH1N2T", "DRZ", "TNCSY", "ACTSO", "UVC")
# 这些名字属于 camsys 顶层（cam->base）/其它 SoC 变体，和 raw/yuv 实例共用同一组偏移，
# 不能拿来给实例页命名（详见 docs/INIT_STATE_DIFF_20261123.md 第 3 节）。
NOISE = re.compile(r"^REG_(HALT\d|ULTRA_HALT|PREULTRA_HALT|CAMSYS_|FLASH|DMA_DBG_)")
TPL = os.path.join(ROOT, "logs", "hyperos", "tables", "cq_template.txt")

DMA_WORDS = {0x20: "CON0", 0x24: "CON1", 0x28: "CON2", 0x2C: "CON3",
             0x30: "CON4", 0x34: "ERR_STAT"}
FBC = {0x2C00: "FBC_R1A", 0x3780: "FBC_R2A"}


def load_header():
    """-> {page: {offset: name}}, {offset: [(name, page_or_None)]}"""
    bypage = {3: {}, 5: {}, None: {}}
    allmap = {}
    for hdr in HDRS:
        inst = None
        for raw in open(hdr, encoding="utf-8", errors="replace"):
            line = raw.strip()
            m = re.match(r"/\*\s*CAMSYS_(RAW|YUV)\b", line)
            if m:
                inst = 3 if m.group(1) == "RAW" else 5
                continue
            m = re.match(r"#define\s+(REG_\w+)\s+(0x[0-9a-fA-F]{4})\b", line)
            if not m:
                continue
            name, off = m.group(1), int(m.group(2), 16)
            slot = bypage[inst]
            prev = slot.get(off)
            if prev is None or (NOISE.match(prev) and not NOISE.match(name)):
                slot[off] = name
            allmap.setdefault(off, []).append((name, inst))
    for k in (0x2C00, 0x3780):
        bypage[3][k] = FBC[k]
        allmap.setdefault(k, []).append((FBC[k], 3))
    return bypage, allmap


def load_windows():
    """模块窗口表（来自 docs/ISP_MTK_CCD_REVERSE.md 的 base_arr）。"""
    try:
        sys.path.insert(0, HERE)
        import cq_module_map as cmm
        doc = os.path.join(ROOT, "docs", "ISP_MTK_CCD_REVERSE.md")
        return sorted(cmm.module_windows(cmm.parse_modules(doc)),
                      key=lambda t: (t[2], t[3]))
    except Exception:
        return []


def window_name(page, off, wins):
    """offset 落在哪个模块窗口里 -> '模块+0xNN'（取最近的、且 offset>=窗口起点）。"""
    best = None
    for name, _raw, wpage, woff in wins:
        if wpage == page and off >= woff and off - woff < 0x800:
            if best is None or woff > best[1]:
                best = (name, woff)
    return ("%s+0x%x" % (best[0], off - best[1]), "module-window") if best else (None, "no-window")


def resolve(page, off, bypage, allmap, wins=()):
    """Best-effort canonical name."""
    own = bypage.get(page, {})
    other = 3 if page == 5 else 5
    if off in own:
        return own[off], "define"
    # inside a DMA block of this page?  (only blocks defined as *_BASE)
    for base, name in sorted(own.items(), reverse=True):
        if base < off and off - base in DMA_WORDS and name.endswith("_BASE"):
            return "%s+%s" % (name, DMA_WORDS[off - base]), "dma-word"
    for base, pre in FBC.items():
        if base <= off < base + 0x30:
            idx = (off - base) // 8
            which = "CTL1" if (off - base) % 8 == 0 else "CTL2"
            return "%s_%s[%d]" % (pre, which, idx), "fbc"
    # 精确 define（可能落在另一页的注释块里）优先于模块窗口推断
    saved = None
    if off in allmap:
        cands = [c for c in allmap[off] if not NOISE.match(c[0])] or allmap[off]
        yuv = [n for n, _p in cands if any(k in n for k in YUVISH)]
        raw = [n for n, _p in cands if not any(k in n for k in YUVISH)]
        pick = (yuv if page == 5 else raw) or [n for n, _p in cands]
        saved = (pick[0], "cross-page")
    if saved:
        return saved
    n, how = window_name(page, off, wins)
    if n:
        return n, how
    return None, "no-define"


def parse_template():
    out = []
    for line in open(TPL, encoding="utf-8"):
        m = re.match(r"(\d+)\s+p(\d)\s+([0-9a-f]{4})\s+cnt=\s*(\d+)\s+"
                     r"val=0x[0-9a-f]+\s*:\s*(.*)$", line.strip())
        if m:
            out.append((int(m.group(1)), int(m.group(2)),
                        int(m.group(3), 16), int(m.group(4)),
                        m.group(5).split()))
    return out


def report_md():
    bypage, allmap = load_header()
    wins = load_windows()
    rows = parse_template()
    L = ["# 厂商 CQ 表逐偏移寄存器名（页区分）", "",
         "生成：`tools/reg_names.py --md`。名称来源：厂商 OSS 树 `mtk_cam-regs.h`",
         "（按 `/* CAMSYS_RAW 0x1a03 */` / `/* CAMSYS_YUV 0x1a05 */` 注释分页）。", "",
         "## MAIN 表", "",
         "| entry | 页 | 偏移 | 字数 | 名称 | 依据 |", "|---|---|---|---|---|---|"]
    unknown = 0
    for e, page, off, cnt, _w in rows:
        name, how = resolve(page, off, bypage, allmap, wins)
        if name is None:
            unknown += 1
        L.append("| %d | p%d | %04x | %d | `%s` | %s |"
                 % (e, page, off, cnt, name or "（无 define）", how))
    L += ["", "统计：%d 条，其中 %d 条在厂商头文件里**没有任何 define**。" % (len(rows), unknown), "",
          "## 命名口径注意事项", "",
          "* 同一个数字在 p3 / p5 是**不同寄存器**，必须带页解释：",
          "  `0x4880` p3=IMGO_R1_BASE、p5=RZH1N2TO_R1_BASE；",
          "  `0x4a40` p3=AAO_R1_BASE、p5=DRZS4NO_R3_BASE；",
          "  `0x4780` p3=AAI_R1_BASE、p5=YUVO_R2_BASE；",
          "  `0x47c0` p3=CACI_R1_BASE、p5=YUVBO_R2_BASE。",
          "* `0x0100` / `0x00c8` / `0x00cc` / `0x0060` 这类控制寄存器在头文件里有单一定义；",
          "  `0x2c00`/`0x3780` 是 FBC 寄存器数组基址（`REG_FBC_CTL1(base,idx)=base+idx*8`）。",
          "* 块内第 2..n 个字按 `DMA_OFFSET_CON0..CON4`（+0x20/+0x24/+0x28/+0x2c/+0x30）与",
          "  `DMA_OFFSET_ERR_STAT`（+0x34）命名 —— 即「DMA 基址块 + CON0 = 尺寸/stride」。", "",
          "## 复现", "", "```bash", "tools/reg_names.py", "```", ""]
    return "\n".join(L)


def main():
    bypage, allmap = load_header()
    wins = load_windows()
    if "--offset" in sys.argv:
        off = int(sys.argv[sys.argv.index("--offset") + 1].lstrip("0x"), 16)
        page = int(sys.argv[sys.argv.index("--page") + 1]) if "--page" in sys.argv else 3
        print(resolve(page, off, bypage, allmap, wins))
        return
    if "--md" in sys.argv:
        p = sys.argv[sys.argv.index("--md") + 1]
        open(p, "w", encoding="utf-8").write(report_md())
        print("wrote %s" % p)
        return
    print("%-4s %-3s %-6s %-3s %-22s %s" % ("entry", "pg", "off", "cnt", "name", "how"))
    for e, page, off, cnt, _w in parse_template():
        name, how = resolve(page, off, bypage, allmap, wins)
        print("%-4d p%-2d %-6s %-3d %-22s %s"
              % (e, page, "%04x" % off, cnt, name or "-", how))


if __name__ == "__main__":
    main()
