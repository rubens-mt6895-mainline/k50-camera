#!/usr/bin/env python3
"""Map the vendor CQ *SUB* table (the per-frame delta) and check our composer.

Ground truth
------------
`logs/hyperos/tables/cq_template.txt` is the vendor steady-state CQ dumped as
`idx page off cnt val=<iova> : words`.  Entries 0..146 are the MAIN thread,
entries 147..158 are the SUB thread (12 blocks, 66 words) -- the vendor splits
the per-frame dynamic writes into SUB so that MAIN can stay static.

`logs/hyperos/dump_4473.bin` / `dump_4475.bin` are two consecutive-ish frames
(frame number 4473 and 4475); diffing their value words tells us which entries
are live-per-frame rather than constant.

Usage
-----
  ./sub_map.py                 # print the mapping table
  ./sub_map.py --md FILE       # write the markdown report
"""
import os
import re
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
TPL = os.path.join(ROOT, "logs", "hyperos", "tables", "cq_template.txt")
DUMPS = [os.path.join(ROOT, "logs", "hyperos", "dump_4473.bin"),
         os.path.join(ROOT, "logs", "hyperos", "dump_4475.bin")]
PORT_RAW = os.path.join(ROOT, "out", "isp_port", "drivers", "media", "platform",
                        "mtk-isp", "camsys", "isp7_1", "cam", "mtk_cam-raw.c")

sys.path.insert(0, HERE)
import cq_decode  # noqa: E402  (reuse the register-name loader)

# 0x0000 in the CAMCTL page is REG_CTL_EN; cq_decode's loader picks up
# CAMSYS_CG_CON from an earlier #define with the same offset.
FIXUP = {0x0000: "CTL_EN", 0x4968: "(unnamed; FHO ctl)", 0x4910: "(unnamed)",
         0x00A4: "CAMCTL_FBC_RCNT_INC", 0x4980: "RZH1N2TBO_R3_BASE"}


def names():
    n = cq_decode.load_names()
    n.update(FIXUP)
    return n


def parse_template():
    """-> (main, sub) lists of dicts {idx, page, off, cnt, words}"""
    main, sub = [], []
    for line in open(TPL, encoding="utf-8"):
        m = re.match(r"(\d+)\s+p(\d)\s+([0-9a-f]{4})\s+cnt=\s*(\d+)\s+"
                     r"val=0x[0-9a-f]+\s*:\s*(.*)$", line.strip())
        if not m:
            continue
        idx, page, off, cnt, rest = (int(m.group(1)), int(m.group(2)),
                                     int(m.group(3), 16), int(m.group(4)),
                                     m.group(5).split())
        e = {"idx": idx, "page": page, "off": off, "cnt": cnt,
             "words": [int(w, 16) for w in rest]}
        (sub if idx >= 147 else main).append(e)
    return main, sub


def dump_blocks():
    """-> [{ (page, off): [words] }] straight from the binary dumps.

    `cq_decode.py table` prints the SUB entries with only an IOVA, so the value
    words are read here directly: a word at IOVA `iova` sits at file offset
    `HDR + (iova - cq_iova)` (the dump copies the whole 64 KB CQ buffer).
    """
    import struct
    out = []
    for path in DUMPS:
        if not os.path.exists(path):
            out.append(None)
            continue
        res = subprocess.run([sys.executable, os.path.join(HERE, "cq_decode.py"),
                              "table", path], capture_output=True, text=True)
        cq_iova = 0
        m = re.search(r"cq_iova=(0x[0-9a-fA-F]+)", res.stdout)
        if m:
            cq_iova = int(m.group(1), 16)
        blob = open(path, "rb").read()
        blocks = {}
        for line in res.stdout.splitlines():
            m = re.match(r"\[\s*(?:sub\s*)?(\d+)\]\s+p(\d)\s+([0-9a-f]{5})\s+"
                         r"(?:\S+\s+)?cnt=\s*(\d+)", line)
            if not m:
                continue
            page, off, cnt = int(m.group(2)), int(m.group(3), 16) & 0xffff, \
                int(m.group(4))
            m2 = re.search(r"iova=(0x[0-9a-fA-F]+)", line)
            words = []
            if m2:
                fo = cq_decode.HDR + (int(m2.group(1), 16) - cq_iova)
                if 0 <= fo and fo + 4 * cnt <= len(blob):
                    words = list(struct.unpack_from("<%dI" % cnt, blob, fo))
            else:
                for w in line.split("cnt=")[1].split(None, 1)[-1].split():
                    try:
                        words.append(int(w, 16))
                    except ValueError:
                        break
            blocks[(page, off)] = words
        out.append(blocks)
    return out


def our_sub_writes():
    """Offset -> call-site line for every mtk_cq_append(&sub, ...) in the port."""
    hits = {}
    src = open(PORT_RAW, encoding="utf-8", errors="replace").read().splitlines()
    for i, line in enumerate(src, 1):
        m = re.search(r"mtk_cq_append\(&sub,\s*\w+\s*\+\s*(0x[0-9a-fA-F]+)", line)
        if m:
            hits.setdefault(int(m.group(1), 16), []).append(i)
    return hits


def main_live():
    """MAIN blocks whose value words differ between the two dumps."""
    main, _ = parse_template()
    dumps = dump_blocks()
    if not all(dumps):
        return []
    out = []
    for e in main:
        a, b = dumps[0].get((e["page"], e["off"])), dumps[1].get((e["page"], e["off"]))
        if a and b and a != b:
            out.append((e, [i for i, (x, y) in enumerate(zip(a, b)) if x != y]))
    return out


def build():
    main, sub = parse_template()
    dumps = dump_blocks()
    nm = names()
    ours = our_sub_writes()
    rows = []
    for e in sub:
        key = (e["page"], e["off"])
        live = None
        if all(dumps):
            a, b = dumps[0].get(key), dumps[1].get(key)
            if a is not None and b is not None:
                live = a != b
        rows.append(dict(e, name=nm.get(e["off"], "?"), live=live,
                         ours=ours.get(e["off"], [])))
    return main, rows, dumps


def fmt_words(ws, n=6):
    s = " ".join("%08x" % w for w in ws[:n])
    return s + (" …" if len(ws) > n else "")


def report_md(main, rows, dumps):
    L = []
    L.append("# 厂商 CQ SUB 表：每帧增量区逐块语义")
    L.append("")
    L.append("生成：`tools/sub_map.py --md`。数据源 `logs/hyperos/tables/cq_template.txt`"
             "（MAIN = entry 0..146，SUB = entry 147..158）+ 两份真机 dump "
             "`dump_4473.bin`/`dump_4475.bin`（整表逐字对比，找**逐帧变化**的块）。")
    L.append("")
    L.append("## 一句话结论")
    L.append("")
    L.append("SUB 线程不是“第二份配置”，而是**厂商每帧重写的动态尾巴**："
             "DMA 基址（RZH1N2TBO_R3）、**帧序号**、IMGO 缓冲额度、"
             "CTL_EN/CTL_MISC 的就绪位、以及 SUB 线程自己的清场。"
             "MAIN 保持静态，SUB 每帧新值 —— 这正是“每帧 CQ”的分工。")
    L.append("")
    L.append("## 逐块对照")
    L.append("")
    L.append("| # | 页 | 偏移 | 寄存器 | 字数 | 值（前 6 字） | 逐帧变化 | 我方 SUB 写点 |")
    L.append("|---|---|---|---|---|---|---|---|")
    for e in rows:
        live = "—" if e["live"] is None else ("**是**" if e["live"] else "否")
        ours = ", ".join("%d" % x for x in e["ours"]) or "**无**"
        L.append("| %d | p%d | %04x | %s | %d | `%s` | %s | %s |"
                 % (e["idx"], e["page"], e["off"], e["name"], e["cnt"],
                    fmt_words(e["words"]), live, ours))
    L.append("")
    ml = main_live()
    L.append("## MAIN 侧同样只有 DMA 基址是 live")
    L.append("")
    if ml:
        L.append("两份 dump 里 MAIN 有 %d 块逐帧变化，变化的字**全部是第 0 字**"
                 "（各 DMA 输出的 40 位基址低半）：" % len(ml))
        L.append("")
        L.append("```")
        for e, idxs in ml:
            L.append("p%d %04x %-22s 变化字位 %s"
                     % (e["page"], e["off"], names().get(e["off"], "?"),
                        ",".join(str(i) for i in idxs)))
        L.append("```")
    else:
        L.append("（dump 缺失，跳过）")
    L.append("")
    L.append("## 帧序号是硬证据")
    L.append("")
    L.append("`0x4994 = REG_FRAME_SEQ_NUM`，两份 dump 的值正好等于当时的帧号："
             "4473 → `0x1179`，4475 → `0x117b`（不是常量）。"
             "端口里 `p_fseq_write` 的旧注释（test62）说“厂商从不写这个寄存器”是**错的**，"
             "而该参数默认 0 恰好把厂商每帧都做的那次写入关掉了。")
    L.append("")
    return "\n".join(L)


def main_():
    m, rows, dumps = build()
    if "--md" in sys.argv:
        p = sys.argv[sys.argv.index("--md") + 1]
        open(p, "w", encoding="utf-8").write(report_md(m, rows, dumps))
        print("wrote %s" % p)
        return
    print("MAIN entries: %d  SUB entries: %d" % (len(m), len(rows)))
    for e in rows:
        print("p%d %04x %-24s cnt=%-3d live=%s ours=%s  %s"
              % (e["page"], e["off"], e["name"], e["cnt"],
                 "-" if e["live"] is None else ("Y" if e["live"] else "n"),
                 e["ours"] or "-", fmt_words(e["words"], 4)))


if __name__ == "__main__":
    main_()
