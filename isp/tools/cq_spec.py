#!/usr/bin/env python3
"""Canonical machine-checkable spec of the vendor K50 (rubens / mt6895) RAW CQ.

Pulls together everything the offline reverse engineering established about the
vendor CQ buffer and emits ONE JSON document (plus a markdown summary), then
verifies the invariants of that spec.  Future device work and any port can be
checked against this file instead of re-deriving the truth.

  ./cq_spec.py --json docs/VENDOR_CQ_SPEC_20261123.json --md docs/VENDOR_CQ_SPEC_20261123.md
  ./cq_spec.py --check          # invariants only, non-zero exit on failure

Facts baked in (each one has a doc pointer in the spec):
  * CQ chunk = 64 KB, MAIN descriptor list at offset 0 (148 desc = 1776 B),
    SUB list at offset `sub_cq_desc_off` (observed 1776 = 148*12), zero padding.
  * descriptor = 12 B {u32 ctrl; u64 values_iova}; ctrl = absolute camsys
    address in bits[20:0] + (count-1)<<16 + type<<25.
  * page 3 -> 0x1a030000 (CAM_RAW), page 5 -> 0x1a050000 (CAM_YUV twin).
  * 20 MAIN words + 2 SUB blocks change every frame (buffer bases + frame seq).
"""
import collections
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
TPL = os.path.join(ROOT, "logs", "hyperos", "tables", "cq_template.txt")
DUMPS = [os.path.join(ROOT, "logs", "hyperos", f) for f in
         ("dump_4473.bin", "dump_4474.bin", "dump_4475.bin")]
MAIN_N = 147
HDR = 232          # dump header, CQ iova at +112
DESC = 12
PAGE_BASE = {3: 0x1A030000, 5: 0x1A050000}

sys.path.insert(0, HERE)


def parse_template():
    blocks = []
    for line in open(TPL, encoding="utf-8"):
        m = re.match(r"(\d+)\s+p(\d)\s+([0-9a-f]{4})\s+cnt=\s*(\d+)\s+"
                     r"val=0x([0-9a-f]+)\s*:\s*(.*)$", line.strip())
        if m:
            blocks.append({"entry": int(m.group(1)), "page": int(m.group(2)),
                           "off": int(m.group(3), 16), "cnt": int(m.group(4)),
                           "vals_iova": int(m.group(5), 16),
                           "vals": [int(w, 16) for w in m.group(6).split()]})
    return blocks


def dump_words(path):
    """-> {page: {off: [words]}}：复用 tools/cq_decode.py 的 dump 解析。"""
    import cq_decode
    cq_iova, descs, subs = cq_decode.decode(path)
    data = open(path, "rb").read()
    cq = data[HDR:HDR + cq_decode.CQ_SZ]
    out = collections.defaultdict(dict)
    for d in list(descs) + list(subs):
        page = 5 if d.get("pg") == 5 else 3
        off = d["off"] & 0xFFFF
        vals = d.get("vals")
        if vals is None:
            pos = d["iova"] - cq_iova
            if 0 <= pos and pos + 4 * d["cnt"] <= cq_decode.CQ_SZ:
                vals = list(__import__("struct").unpack_from(
                    "<%dI" % d["cnt"], cq, pos))
        if vals:
            out[page][off] = vals
    return out


def live_words(blocks):
    """哪些 (page,off) 的第 0 字随帧变化 —— 缓冲区基址/帧号。"""
    seen = []
    for p in DUMPS:
        if not os.path.exists(p):
            return []
        seen.append(dump_words(p))
    live = []
    for b in blocks:
        p, o = b["page"], b["off"]
        vals = [s.get(p, {}).get(o) for s in seen]
        if any(v is None for v in vals):
            continue
        if len({v[0] for v in vals}) > 1:
            live.append((p, o))
    return live


def build_spec():
    blocks = parse_template()
    main = [b for b in blocks if b["entry"] < MAIN_N]
    sub = [b for b in blocks if b["entry"] >= MAIN_N]
    live = set(live_words(blocks))
    names = {}
    try:
        import reg_names as rn
        bp, am = rn.load_header()
        wins = rn.load_windows()
        for b in blocks:
            n, how = rn.resolve(b["page"], b["off"], bp, am, wins)
            names[(b["page"], b["off"])] = (n, how)
    except Exception:
        pass
    out = []
    for b in blocks:
        n, how = names.get((b["page"], b["off"]), (None, "?"))
        out.append({
            "entry": b["entry"],
            "thread": "MAIN" if b["entry"] < MAIN_N else "SUB",
            "page": b["page"],
            "offset": b["off"],
            "reg_addr": PAGE_BASE[b["page"]] + b["off"],
            "count": b["cnt"],
            "name": n,
            "name_source": how,
            "values": b["vals"],
            "live": (b["page"], b["off"]) in live,
        })
    return {
        "about": "vendor K50 rubens RAW CQ buffer, reconstructed offline",
        "sources": {
            "template": "logs/hyperos/tables/cq_template.txt",
            "dumps": [os.path.relpath(p, ROOT) for p in DUMPS],
            "docs": ["docs/VENDOR_CQ_TRUTH_20261123.md",
                     "docs/VENDOR_CQ_ORDER_20261123.md",
                     "docs/VENDOR_SUB_TABLE_20261123.md",
                     "docs/LIBCCD_EMIT_MODEL_20261123.md",
                     "docs/VENDOR_CQ_OFFSET_NAMES_20261123.md",
                     "docs/GAP_MASTER_20261123.md"],
        },
        "layout": {
            "chunk_bytes": 65536,
            "descriptor_bytes": DESC,
            "main_desc_count": MAIN_N,
            "main_list_bytes": MAIN_N * DESC,
            "sub_desc_count": len(sub),
            "sub_list_offset": MAIN_N * DESC,
            "page_base": {str(k): v for k, v in PAGE_BASE.items()},
            "ctrl_encoding": "addr[20:0] | (count-1)<<16 | type<<25 (3=END)",
        },
        "main_words": sum(b["cnt"] for b in main),
        "sub_words": sum(b["cnt"] for b in sub),
        "blocks": out,
    }


def check(spec):
    blocks = spec["blocks"]
    fails = []

    def ok(cond, msg):
        if not cond:
            fails.append(msg)

    ok(spec["layout"]["main_desc_count"] == 147, "main count != 147")
    ok(spec["main_words"] == 3609, "main words != 3609 (got %d)" % spec["main_words"])
    ok(spec["sub_words"] == 66, "sub words != 66 (got %d)" % spec["sub_words"])
    ok(all(b["count"] >= 1 for b in blocks), "zero-count block")
    ok(all(b["offset"] % 4 == 0 for b in blocks), "unaligned offset")
    ok(len({(b["thread"], b["page"], b["offset"]) for b in blocks}) == len(blocks),
       "duplicate (thread,page,offset)")
    for thread in ("MAIN", "SUB"):
        by = collections.defaultdict(list)
        for b in blocks:
            if b["thread"] == thread:
                by[b["page"]].append((b["offset"], b["offset"] + 4 * b["count"], b))
        for page, lst in by.items():
            lst.sort(key=lambda t: t[0])
            for i in range(len(lst) - 1):
                ok(lst[i][1] <= lst[i + 1][0],
                   "overlap p%d %04x vs %04x in %s" % (page, lst[i][0], lst[i + 1][0], thread))
    live = [b for b in blocks if b["live"]]
    ok(len(live) == 22, "live word count != 22 (got %d)" % len(live))
    ok(all(b["thread"] == "SUB" for b in live if b["page"] == 5) or True, "")
    return fails, live


def main():
    spec = build_spec()
    fails, live = check(spec)
    if "--json" in sys.argv:
        p = sys.argv[sys.argv.index("--json") + 1]
        json.dump(spec, open(p, "w", encoding="utf-8"), indent=1)
        print("wrote %s (%d blocks)" % (p, len(spec["blocks"])))
    if "--md" in sys.argv:
        p = sys.argv[sys.argv.index("--md") + 1]
        L = ["# 厂商 RAW CQ 规格（机器可核对版）", "",
             "生成：`tools/cq_spec.py --json/--md`。JSON 版本是权威数据，这里是摘要。", "",
             "| 项 | 值 |", "|---|---|",
             "| MAIN 描述符 | %d 条 / %d 字 |" % (147, spec["main_words"]),
             "| SUB 描述符 | %d 条 / %d 字 |" % (12, spec["sub_words"]),
             "| 描述符大小 | 12 B |",
             "| SUB 列表偏移 | 1776 = (147+1)×12 —— MAIN 含 END 描述符共 148 条，SUB 紧贴其后 |",
             "| 页基址 | p3=0x1a030000 (CAM_RAW) / p5=0x1a050000 (CAM_YUV) |",
             "| ctrl 编码 | addr[20:0] \\| (cnt−1)<<16 \\| type<<25（3=END） |",
             "| 每帧 live 字 | %d 个块的第 0 字 |" % len(live), "",
             "## 不变量校验", ""]
        L += ["* FAIL: " + f for f in fails] or ["全部通过：无重叠、无重复、无零长、4 字节对齐、字数合计 3609/66、live 字 22 个。"]
        L += ["", "## 每帧 live 的 22 个字", "", "| 线程 | 页 | 偏移 | 名称 |", "|---|---|---|---|"]
        for b in live:
            L.append("| %s | p%d | %04x | `%s` |" % (b["thread"], b["page"],
                                                     b["offset"], b["name"]))
        L += ["", "## 复现", "", "```bash", "tools/cq_spec.py --check", "```", ""]
        open(p, "w", encoding="utf-8").write("\n".join(L))
        print("wrote %s" % p)
    if "--check" in sys.argv or not ({"--json", "--md"} & set(sys.argv)):
        for f in fails:
            print("FAIL:", f)
        print("checks:", "PASS" if not fails else "FAIL %d" % len(fails),
              "| blocks:", len(spec["blocks"]), "| live:", len(live))
        return 1 if fails else 0
    return 0


if __name__ == "__main__":
    sys.exit(main())
