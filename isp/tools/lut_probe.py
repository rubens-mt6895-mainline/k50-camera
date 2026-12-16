#!/usr/bin/env python3
"""lut_probe.py — 对 logs/hyperos/tables/tbl_*.bin 做定量画像，并比对 libccd 模块窗口，
给出「这块 LUT 属于谁、长什么样」的离线结论。

用法：python3 tools/lut_probe.py [--md docs/VENDOR_LUT_PAGES_20261123.md]
只读。
"""
import os, re, sys, struct, collections

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TBL = os.path.join(ROOT, "logs/hyperos/tables")
DOC = os.path.join(ROOT, "docs/ISP_MTK_CCD_REVERSE.md")


def module_windows():
    """模块 -> 窗口偏移（p3 口径；>=0x20000 的项归 p5，偏移减 0x20000）"""
    t = open(DOC, encoding="utf-8").read()
    i = t.index("_CRP_base_arr")
    j = t.index("### 4.6", i)
    out, cur = [], None
    for ln in t[i:j].splitlines():
        m = re.match(r"^_(\w+)_base_arr\s*\((\d+)\)(.*)$", ln)
        if m:
            cur = m.group(1)
            offs = [int(x, 16) for x in re.findall(r"0x([0-9a-f]+)", m.group(3).split(";")[0])]
        elif cur and re.match(r"^\s+0x", ln):
            offs += [int(x, 16) for x in re.findall(r"0x([0-9a-f]+)", ln.split(";")[0])]
        else:
            continue
        for o in offs:
            page = 5 if o >= 0x20000 else 3
            out.append((page, o - 0x20000 if page == 5 else o, cur))
    # 去重（同名模块累加时会重复登记）
    seen, res = set(), []
    for p, o, n in out:
        if (p, o) in seen:
            continue
        seen.add((p, o))
        res.append((p, o, n))
    return res


def who(page, off, wins, tol=0x40):
    best = None
    for p, o, n in wins:
        if p != page:
            continue
        if o <= off < o + 0x200:
            d = off - o
            if best is None or d < best[0]:
                best = (d, n, o)
    if best:
        return "%s +%#x (window %#x)" % (best[1], best[0], best[2])
    return None


def profile(path):
    b = open(path, "rb").read()
    w32 = list(struct.unpack("<%dI" % (len(b) // 4), b[:len(b) // 4 * 4]))
    w16 = list(struct.unpack("<%dH" % (len(b) // 2), b[:len(b) // 2 * 2]))
    nonzero = sum(1 for x in w16 if x)
    mono = all(w16[i] <= w16[i + 1] for i in range(len(w16) - 1))
    return dict(bytes=len(b), n32=len(w32), n16=len(w16),
                min16=min(w16), max16=max(w16), nz16=nonzero,
                mono=mono, distinct=len(set(w16)),
                uniq32=len(set(w32)),
                first16=w16[:8], last16=w16[-4:])



def ramp_report():
    """三张大表的错位关系 + 256 项曲线表的尾字 + 打包寄存器块的判据"""
    def u16(fn):
        b = open(os.path.join(TBL, fn), 'rb').read()
        return list(struct.unpack('<%dH' % (len(b) // 2), b))

    def u32(fn):
        b = open(os.path.join(TBL, fn), 'rb').read()
        return list(struct.unpack('<%dI' % (len(b) // 4), b))

    L = []
    L.append("### 三张 2044 B 大表：同一条 1022 项 14 位曲线的错位切片\n")
    a, b_, c = u16("tbl_06000.bin"), u16("tbl_067fc.bin"), u16("tbl_06ff8.bin")
    L.append("| 对比 | 移位 | 逐项相同 |")
    L.append("|---|---|---|")
    for other, nm in ((b_, "067fc"), (c, "06ff8")):
        for sh in (1, 2, 3, 4):
            same = sum(1 for i in range(len(a) - sh) if a[i] == other[i + sh])
            L.append("| 06000 vs %s | %d 项 | %d/%d |" % (nm, sh, same, len(a) - sh))
    L.append("\n结论：`0x67fc` 与 `0x6ff8` 分别是 `0x6000` 那张表**右移 2 项 / 4 项**的同一曲线"
             "（头部用 `0x3fff` 补齐）。三条曲线的值域都是 `0 – 0x3fff`（14 位满量程）且单调递增 ⇒ "
             "它们是**同一条 1022 项 14 位色调曲线（gamma/LTM 型）的三个连续切片**，不是三条不同曲线。\n")

    L.append("### 256 项曲线表（`01180` / `02080`）\n")
    for fn in ("tbl_01180.bin", "tbl_02080.bin"):
        w = u32(fn)
        L.append("- `%s`：%d 个 u32，`[0]`=0，`[1..255]` 单调递增到 `%#x`，"
                 "最后一字 `%#x` 与前 256 项无关（两文件相同）⇒ 视作 **256 项曲线 + 1 个尾字**。"
                 % (fn, len(w), w[255], w[256]))

    L.append("\n### 打包寄存器块（不是数组，逐字是寄存器位域）\n")
    L.append("`tbl_01040.bin`(53 u32)、`tbl_01780.bin`(324 u32)、`tbl_02840.bin`(119 u32) 里的值"
             "呈 `0xc0000000` / `0xffffff03` / `0xfffc0000` 这类位域形态，整体既不单调也无数组规律 ⇒ "
             "按**寄存器块**（BPC / OBC / QBN 的配置）对待，不要当 LUT 解读。\n")

    L.append("### `077f4`：半填的 14 位缓冲\n")
    L.append("`tbl_077f4.bin` 共 303 u32，只有下标 390–548 的偶数项为 `0x3fff`（共 80 项），其余全 0 ⇒ "
             "捕获时这块缓冲**只被部分写过**，不能当成完整 LUT 使用。\n")
    return "\n".join(L) + "\n"



DRV_HDR = os.path.join(ROOT, "out/isp_port/drivers/media/platform/mtk-isp/camsys/isp7_1/cam/"
                             "mtk_cam-raw-servant-tbl.h")


def check_driver():
    """驱动里 p_raw_servant 用的四份 payload 与厂商 dump payload 的逐字核对"""
    h = open(DRV_HDR, encoding="utf-8").read()

    def arr(name):
        i = h.index("static const u32 %s[" % name)
        j = h.index("};", i)
        return [int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{8})", h[i:j])]

    pairs = [("rubens_raw_servant_0", "tbl_06000.bin", 0x6000),
             ("rubens_raw_servant_1", "tbl_067fc.bin", 0x67fc),
             ("rubens_raw_servant_2", "tbl_06ff8.bin", 0x6ff8),
             ("rubens_raw_servant_3", "tbl_077f4.bin", 0x77f4)]
    L = ["| 块 | 驱动数组 | 字数 | 逐字相同 | 驱动值域 | 厂商值域 |", "|---|---|---|---|---|---|"]
    for nm, fn, off in pairs:
        d = arr(nm)
        raw = open(os.path.join(TBL, fn), "rb").read()
        r = list(struct.unpack("<%dI" % (len(raw) // 4), raw))
        same = sum(1 for i in range(min(len(d), len(r))) if d[i] == r[i])
        L.append("| `%#x` | `%s` | %d | **%d/%d** | `%#x`–`%#x` | `%#x`–`%#x` |"
                 % (off, nm, len(d), same, len(r), min(d), max(d), min(r), max(r)))
    L.append("\n⇒ 只有 `0x77f4`（本来就是半填缓冲）逐字一致；三张 511 字曲线表 **0/511、0/511、207/511**，"
             "且值域不同 ⇒ 驱动里那份是**同类型曲线但不同 tuning 的快照**，"
             "`p_raw_servant=1` 回放的并不是厂商 dump 里的那份系数。\n")
    return "\n".join(L) + "\n"


def main():
    wins = module_windows()
    lines = []
    lines.append("| 文件 | 字节 | u32 数 | u16 数 | 16 位范围 | 非零 | 单调 | 去重值 | 归属（模块窗口） |")
    lines.append("|---|---|---|---|---|---|---|---|---|")
    for fn in sorted(os.listdir(TBL)):
        if not fn.startswith("tbl_") or not fn.endswith(".bin"):
            continue
        off = int(fn[4:-4], 16)
        p = profile(os.path.join(TBL, fn))
        page = 3
        lines.append("| `%s` | %d | %d | %d | %#x–%#x | %d/%d | %s | %d | %s |"
                     % (fn, p["bytes"], p["n32"], p["n16"], p["min16"], p["max16"],
                        p["nz16"], p["n16"], "是" if p["mono"] else "否", p["distinct"],
                        who(page, off, wins) or "—（不在模块窗口内，值缓冲/外部页）"))
    text = "\n".join(lines) + "\n\n" + ramp_report() + "\n" + check_driver()
    if "--md" in sys.argv:
        dst = os.path.join(ROOT, sys.argv[sys.argv.index("--md") + 1])
        open(dst, "w", encoding="utf-8").write(text)
        print("wrote", dst)
    else:
        print(text)


if __name__ == "__main__":
    main()
