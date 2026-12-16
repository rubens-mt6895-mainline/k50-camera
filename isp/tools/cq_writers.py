#!/usr/bin/env python3
"""cq_writers.py — 组装真相表：每个 CQ 块「厂商写哪条线程 / 我方哪一行、在什么开关下、写哪条线程」。

用法：
    python3 tools/cq_writers.py                    # 摘要
    python3 tools/cq_writers.py --md <out.md>      # 生成完整表

离线只读：mtk_cam-raw.c / mtk_cam-regs.h / *.h 里的表 / logs/hyperos/tables/cq_template.txt
"""
import os, re, sys, collections

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CAM = os.path.join(ROOT, "out/isp_port/drivers/media/platform/mtk-isp/camsys/isp7_1/cam")
SRC = os.path.join(CAM, "mtk_cam-raw.c")
REGS = os.path.join(CAM, "mtk_cam-regs.h")
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vcq_replay as R

# 表驱动写点的归属：表名 -> (页, 线程)
TABLES = {
    "rubens_kcq_tbl": (3, "main"),
    "rubens_raw_extra_tbl": (3, "main"),
    "rubens_raw_servant_tbl": (3, "main"),
    "rubens_raw_full_tbl": (3, "main"),
    "rubens_vcq_tbl": (3, "main"),
    "rubens_yuv_main_tbl": (5, "main"),
}


def regs_map():
    m = {}
    for ln in open(REGS, encoding="utf-8", errors="replace"):
        g = re.match(r"#define\s+(REG_\w+)\s+(0x[0-9a-fA-F]+)", ln)
        if g:
            m[g.group(1)] = int(g.group(2), 16)
    return m


def table_entries(fn, name):
    """从 .h/.c 里取 { 0xNNNN, cnt, ... } 条目"""
    txt = open(fn, encoding="utf-8", errors="replace").read()
    i = txt.find(name + "[] = {")
    if i < 0:
        return {}
    j = txt.find("\n};", i)
    body = txt[i:j]
    out = {}
    for g in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(\d+)\s*,", body):
        out[int(g.group(1), 16)] = int(g.group(2))
    return out


def all_tables():
    """(page,off) -> (cnt, tablename)"""
    d = {}
    srcs = {SRC: ["rubens_kcq_tbl"],
            os.path.join(CAM, "mtk_cam-raw-extra-tbl.h"): ["rubens_raw_extra_tbl"],
            os.path.join(CAM, "mtk_cam-raw-servant-tbl.h"): ["rubens_raw_servant_tbl"],
            os.path.join(CAM, "mtk_cam-raw-full-tbl.h"): ["rubens_raw_full_tbl"],
            os.path.join(CAM, "mtk_cam-yuv-tbl.h"): ["rubens_yuv_main_tbl"],
            os.path.join(CAM, "mtk_cam-raw-vendor-cq-tbl.h"): ["rubens_vcq_tbl"]}
    for fn, names in srcs.items():
        for n in names:
            pg, tbl = TABLES[n]
            for off, cnt in table_entries(fn, n).items():
                d[(pg, off)] = (cnt, n)
    return d


def block_depths(lines):
    """每行起始的花括号深度（粗略：忽略注释/字符串里的括号）"""
    depth = []
    d = 0
    for ln in lines:
        depth.append(d)
        s = re.sub(r'"(?:[^"\\]|\\.)*"', '""', ln)
        s = re.sub(r"/\*.*?\*/", "", s)
        s = re.sub(r"//.*", "", s)
        d += s.count("{") - s.count("}")
    return depth


def gates(lines):
    """行号 -> [条件文本...]（只保留含 p_ 或 ! 的 if 条件）"""
    depth = block_depths(lines)
    conds = []  # (start_line, end_line, cond)
    for i, ln in enumerate(lines):
        g = re.match(r"\s*(?:\}\s*)?(?:else\s+)?if\s*\((.*)\)\s*\{\s*$", ln)
        if not g:
            continue
        cond = g.group(1).strip()
        d0 = depth[i]
        end = i
        for j in range(i + 1, len(lines)):
            if depth[j] == d0 and lines[j].lstrip().startswith("}"):
                end = j
                break
        conds.append((i, end, cond))
    out = collections.defaultdict(list)
    for i in range(len(lines)):
        best = None
        for a, b, c in conds:
            if a <= i <= b and re.search(r"\bp_\w+", c):
                if best is None or a > best[0]:
                    best = (a, c)
        if best:
            out[i].append(best[1])
    return out


def _calls(txt):
    """扫描所有 mtk_cq_append(...) / RUBENS_STAT_BASE(...) 调用，返回 (行号, 参数列表)"""
    out = []
    for name in ("mtk_cq_append", "RUBENS_STAT_BASE"):
        for m in re.finditer(name + r"\s*\(", txt):
            i = m.end() - 1
            depth = 0
            args, cur = [], []
            while i < len(txt):
                c = txt[i]
                if c == "(":
                    depth += 1
                    if depth == 1:
                        i += 1
                        continue
                elif c == ")":
                    depth -= 1
                    if depth == 0:
                        args.append("".join(cur).strip())
                        break
                if depth == 1 and c == ",":
                    args.append("".join(cur).strip())
                    cur = []
                else:
                    cur.append(c)
                i += 1
            if depth != 0:
                continue
            line = txt.count("\n", 0, m.start()) + 1
            out.append((name, line, args))
    return out


COV = {}


def writers():
    """(page,off) -> {'main':[(line,cnt,gate)], 'sub':[...]}"""
    Rm = regs_map()
    txt = open(SRC, encoding="utf-8", errors="replace").read()
    lines = txt.split("\n")
    G = gates(lines)
    out = collections.defaultdict(lambda: {"main": [], "sub": []})
    # 区间覆盖：(page, tgt) -> [(start, end, line)]，end 不含。用于识别
    # "起始偏移不同、但 cnt 跨过厂商块" 的等价写点（如 SUB 0x0c8 cnt=2 覆盖 0x0cc）。
    COV.clear()

    def gate_of(line):
        gs = [re.sub(r"\s+", " ", c) for c in G.get(line - 1, [])]
        return " && ".join(gs)

    def add(page, off, tgt, cnt, line, gatename=""):
        out[(page, off)][tgt].append((line, cnt, gate_of(line) or gatename))
        step = 4 * cnt if cnt and cnt > 0 else 4
        COV.setdefault((page, tgt), []).append((off, off + step, line))

    for name, line, args in _calls(txt):
        g = gate_of(line)
        if name == "RUBENS_STAT_BASE":
            try:
                add(3, int(args[0], 16), "main", 4, line)
            except (ValueError, IndexError):
                pass
            continue
        if len(args) < 4:
            continue
        tblarg = args[0].replace("&", "").strip()
        if tblarg not in ("b", "sub"):
            continue
        binexpr = args[1]
        terms = [t.strip() for t in binexpr.split("+")]
        page = 5 if any("yuv" in t.lower() for t in terms) else 3
        tgt = "main" if tblarg == "b" else "sub"
        cntexpr = args[3]
        cnt = int(cntexpr) if re.fullmatch(r"\d+", cntexpr) else -1
        offsum, offvar = 0, None
        for t in terms:
            if t in Rm:
                offsum += Rm[t]
            elif re.fullmatch(r"0x[0-9a-fA-F]+", t):
                offsum += int(t, 16)
            elif re.fullmatch(r"\d+", t):
                offsum += int(t)
            elif re.search(r"(?:->|\.)off\b", t):
                offvar = t
        if offvar:
            offexpr = offvar
        else:
            offexpr = hex(offsum)
        if offexpr in Rm:
            add(page, Rm[offexpr], tgt, cnt, line)
        elif re.fullmatch(r"0x[0-9a-fA-F]+", offexpr):
            add(page, int(offexpr, 16), tgt, cnt, line)
        elif re.search(r"(?:->|\.)off\b", offexpr):
            loops = []
            gtxt = gate_of(line)
            for flag, tname in (("p_vendor_cq", "rubens_vcq_tbl"),
                                ("p_raw_extra", "rubens_raw_extra_tbl"),
                                ("p_raw_servant", "rubens_raw_servant_tbl"),
                                ("p_raw_full", "rubens_raw_full_tbl"),
                                ("p_yuv_main", "rubens_yuv_main_tbl")):
                if flag in gtxt:
                    loops.append(tname)
            if not loops:
                for k in range(max(0, line - 40), line):
                    g2 = re.search(r"&?(rubens_\w+_tbl)\[", lines[k])
                    if g2:
                        loops.append(g2.group(1))
            hdr = {"rubens_kcq_tbl": SRC,
                   "rubens_raw_extra_tbl": os.path.join(CAM, "mtk_cam-raw-extra-tbl.h"),
                   "rubens_raw_servant_tbl": os.path.join(CAM, "mtk_cam-raw-servant-tbl.h"),
                   "rubens_raw_full_tbl": os.path.join(CAM, "mtk_cam-raw-full-tbl.h"),
                   "rubens_vcq_tbl": os.path.join(CAM, "mtk_cam-raw-vendor-cq-tbl.h"),
                   "rubens_yuv_main_tbl": os.path.join(CAM, "mtk_cam-yuv-tbl.h")}
            for nm in (loops[-1:] or []):
                pg, _tt = TABLES[nm]
                for o, c in table_entries(hdr[nm], nm).items():
                    add(pg, o, tgt, c, line, "表:" + nm)
    return out


def vendor_threads():
    main, sub = R.split_template(R.parse_template())
    d = {}
    for b in main:
        d[(b["pg"], b["off"])] = ("MAIN", b["cnt"])
    for b in sub:
        d[(b["pg"], b["off"])] = ("SUB", b["cnt"])
    return d


def classify(v, w):
    m, s = w["main"], w["sub"]
    tabs = set()
    if m:
        tabs.add("MAIN")
    if s:
        tabs.add("SUB")
    if not v:
        return "我院多写", "厂商模板无此块；我方写 %s" % "/".join(sorted(tabs))
    vt, vc = v
    if not tabs:
        return "缺口", "厂商 %s cnt=%d，我方无任何写点" % (vt, vc)
    if len(tabs) > 1:
        return "双写", "MAIN×%d SUB×%d（厂商 %s）" % (len(m), len(s), vt)
    only = m or s
    mine = "MAIN" if m else "SUB"
    if mine != vt:
        return "线程错误", "厂商 %s，我方 %s" % (vt, mine)
    cnts = [c for _, c, _ in only if c > 0]
    if cnts and all(c != vc for c in cnts):
        return "字数不一致", "厂商 %d，我方 %s" % (vc, cnts)
    return "一致", ""


def covering(page, tgt, off, cnt):
    """找出把 [off, off+4*cnt) 整段写掉的写点（起始偏移可以不同）。"""
    end = off + 4 * (cnt if cnt and cnt > 0 else 1)
    hits = []
    for (start, stop, line) in COV.get((page, tgt), []):
        if start <= off and end <= stop and start != off:
            hits.append(line)
    return hits


def build():
    W = writers()
    V = vendor_threads()
    rows = []
    for k in sorted(set(W) | set(V)):
        v = V.get(k)
        w = W.get(k, {"main": [], "sub": []})
        st, note = classify(v, w)
        if v and st in ("线程错误", "缺口"):
            cov = covering(k[0], v[0].lower(), k[1], v[1])
            if cov:
                st = "区间覆盖"
                note = ("厂商 %s cnt=%d，我方由起始偏移更早的写点覆盖：%s"
                        % (v[0], v[1], ",".join(str(x) for x in cov)))
        sites = []
        for t in ("main", "sub"):
            for (ln, cnt, gate) in w[t]:
                sites.append("%s@%d%s" % (t.upper(), ln, ("[" + gate + "]") if gate else ""))
        rows.append({"pg": k[0], "off": k[1],
                     "vend": ("%s cnt=%d" % v) if v else "-",
                     "sites": " ".join(sites) or "-",
                     "st": st, "note": note})
    return rows


def main():
    rows = build()
    cnt = collections.Counter(r["st"] for r in rows)
    print("blocks=%d" % len(rows))
    for k, v in cnt.most_common():
        print("  %-10s %d" % (k, v))
    if "--md" in sys.argv:
        dst = os.path.join(ROOT, sys.argv[sys.argv.index("--md") + 1])
        with open(dst, "w", encoding="utf-8") as f:
            f.write("# 组装真相表：每个 CQ 块由谁、在哪条线程、在什么开关下写\n\n")
            f.write("> 自动生成：`python3 tools/cq_writers.py --md "
                    "docs/COMPOSER_TRUTH_TABLE_20261123.md`\n")
            f.write("> 数据源：`logs/hyperos/tables/cq_template.txt`（厂商 dump 4475）"
                    " + `mtk_cam-raw.c` 全部 `mtk_cq_append` 调用点与包含它们的 `p_*` 开关。\n\n")
            f.write("## 汇总\n\n| 状态 | 块数 |\n|---|---|\n")
            for k, v in cnt.most_common():
                f.write("| %s | %d |\n" % (k, v))
            f.write("\n状态含义：`一致`=线程与字数都对得上；`双写`=同一块 MAIN/SUB 各写一次；"
                    "`线程错误`=厂商在另一条线程；`字数不一致`=cnt 不同；`缺口`=我方完全没有写点；"
                    "`我院多写`=厂商模板里没有的块。\n")
            f.write("\n| 页 | 偏移 | 厂商 | 我方写点（行号[开关]） | 状态 | 说明 |\n|---|---|---|---|---|---|\n")
            for r in rows:
                f.write("| %d | `0x%04x` | %s | %s | %s | %s |\n"
                        % (r["pg"], r["off"], r["vend"], r["sites"], r["st"], r["note"]))
        print("wrote", dst)
    for r in rows:
        if r["st"] in ("线程错误", "双写", "缺口", "字数不一致"):
            print("  %-6s p%d %#06x  %s | %s" % (r["st"], r["pg"], r["off"], r["vend"], r["sites"]))


if __name__ == "__main__":
    main()
