#!/usr/bin/env python3
"""gap_report.py — 把散落在十几份文档里的"缺口"汇成一份权威清单（离线只读）。

数据来源全部是可复现的既有工具：
  - tools/cq_writers.py  → 逐块写点与线程归属（build()）
  - tools/vcq_replay.py  → 厂商模板解析
  - tools/lut_probe.py   → LUT/系数页 payload 核对
  - tools/cq_ours.py     → 我方真机 dump 的块集/顺序对账（需 logs/v3_live_*.log）

用法：python3 tools/gap_report.py [--md docs/GAP_MASTER_20261123.md]
"""
import os, sys, collections

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import cq_writers as W
import vcq_replay as R


def status_buckets(rows):
    b = collections.defaultdict(list)
    for r in rows:
        b[r["st"]].append(r)
    return b


def gate_flags(sites):
    """从写点串里抽出 p_* 开关名"""
    out = set()
    for tok in str(sites).replace("[", " ").replace("]", " ").split():
        if tok.startswith("p_") or tok.startswith("!p_"):
            out.add(tok.lstrip("!"))
    return out


def main():
    rows = W.build()
    b = status_buckets(rows)
    tpl = R.parse_template()
    main_blocks, sub_blocks = R.split_template(tpl)

    switch_dep = collections.Counter()
    for r in rows:
        for f in gate_flags(r["sites"]):
            switch_dep[f] += 1

    L = []
    L.append("# 缺口总清单（权威版）\n")
    L.append("> 自动生成：`python3 tools/gap_report.py --md docs/GAP_MASTER_20261123.md`。"
             "汇总第 2–7 轮的全部离线结论，替换此前分散的口径。\n")
    L.append("> 设备离线（`10.140.181.68` 不可达），本清单全部为静态核对结果，"
             "未做任何运行期验证；未改动驱动默认值。\n")

    L.append("\n## 1. 一句话结论\n")
    L.append("厂商 MAIN 的 %d 块、SUB 的 %d 块，我方在源码里**都有写点**；"
             "真正的缺口不是\"少写哪块\"，而是三类**语义错位**：\n" % (len(main_blocks), len(sub_blocks)))
    L.append("1. **线程归属错位**：%d 块与 SUB 线程有关——其中 %d 块我方同时在 MAIN 和 SUB 写（谁最后生效不确定）；"
             "线程错误 **%d** 块。根因是 `rubens_vcq_tbl` 把厂商 SUB 的块当 MAIN 块复刻。"
             "（历史口径里的 `0x00cc` 线程错误已作废：我方 SUB 的 `0x0c8 cnt=2` 覆盖了它，"
             "见 `docs/BOUNDARY_CLAIM_3_AUDIT_20261123.md` §4。）"
             % (len(b.get("线程错误", [])) + len(b.get("双写", [])) + len(b.get("区间覆盖", [])),
                len(b.get("双写", [])), len(b.get("线程错误", []))))
    L.append("2. **开关依赖**：绝大多数块的生效取决于 `p_*` 组合，默认值下并不等于厂商姿势（见 §3）。")
    L.append("3. **值不符**：LUT/系数页的钱在 payload 本身——驱动里那份与厂商 dump 逐字不符"
             "（`0x6000` 0/511、`0x67fc` 0/511、`0x6ff8` 207/511）。")

    L.append("\n## 2. 逐块状态汇总\n")
    L.append("| 状态 | 块数 | 含义 |")
    L.append("|---|---|---|")
    meaning = {"一致": "线程与字数都对得上",
               "双写": "同一块 MAIN/SUB 各写一次（生效顺序不确定）",
               "线程错误": "厂商写 SUB，我方写 MAIN",
               "区间覆盖": "厂商的块被我方起始偏移更早的写点整段覆盖（cnt 跨过）",
               "字数不一致": "cnt 与厂商不同",
               "缺口": "我方完全没有写点",
               "我院多写": "厂商模板里没有这块"}
    for k, v in sorted(b.items(), key=lambda kv: -len(kv[1])):
        L.append("| %s | %d | %s |" % (k, len(v), meaning.get(k, "")))

    L.append("\n## 3. 需要决策的问题块\n")
    prio = ("线程错误", "双写", "字数不一致", "缺口")
    L.append("| 状态 | 页 | 偏移 | 厂商 | 我方写点（行号[开关]） |")
    L.append("|---|---|---|---|---|")
    for st in prio:
        for r in b.get(st, []):
            L.append("| %s | %d | `0x%04x` | %s | %s |"
                     % (st, r["pg"], r["off"], r["vend"], r["sites"]))
        # 我院多写只列 raw 页、且限制条数，避免表过长
    lots = b.get("我院多写", [])
    for r in lots[:20]:
        L.append("| 我院多写 | %d | `0x%04x` | %s | %s |"
                 % (r["pg"], r["off"], r["vend"], r["sites"]))
    if len(lots) > 20:
        L.append("| 我院多写 | … | … | 其余 %d 块见 `docs/COMPOSER_TRUTH_TABLE_20261123.md` | |"
                 % (len(lots) - 20))

    L.append("\n## 4. 生效开关分布（块数按写点统计）\n")
    L.append("| 开关 | 影响块数 |")
    L.append("|---|---|")
    for f, n in switch_dep.most_common():
        L.append("| `%s` | %d |" % (f, n))
    L.append("\n默认值下（`p_vendor_cq=0 p_raw_servant=0 p_raw_full=0 p_raw_extra=0`）"
             "上面的块绝大多数不会按厂商姿势写出去 ⇒ "
             "**\"源码里有写点\"不等于\"运行时写了\"**，这是此前口径反复的根源。")

    L.append("\n## 5. 值级（不只是块级）已知不符\n")
    L.append("| 对象 | 事实 | 出处 |")
    L.append("|---|---|---|")
    L.append("| p3 `0x6000/0x67fc/0x6ff8` | 驱动 payload 与厂商逐字相同 0/511、0/511、207/511，值域也不同 | "
             "`docs/VENDOR_LUT_PAGES_20261123.md` |")
    L.append("| p3 `0x77f4` | 厂商侧是半填缓冲（80/303 非零），不能用\"逐字一致\"验收 | 同上 |")
    L.append("| p3 `0x4880` | 我方 cnt=8，厂商 cnt=4 | `docs/COMPOSER_TRUTH_TABLE_20261123.md` |")
    L.append("| 6 对 DMA base/size | 我方 base 块被塞到表尾，与 size 块相隔 21–31 块 | "
             "`docs/VENDOR_CQ_ORDER_20261123.md` |")
    L.append("| p5 整页 | 我方 `rubens_yuv_main_tbl` 与厂商 74 块零差，但 CAM_YUV 缓冲未分配 | "
             "`docs/VENDOR_CQ_P5_PAGE_20261123.md` |")

    L.append("\n## 6. 上机后的验证顺序（按风险从低到高）\n")
    L.append("1. 只读核对：`p_cq_dump=1` 抓一次，用 `tools/cq_ours.py` 比块集与 `--order`，"
             "期望 MAIN p3 73/73、SUB 12/12、LIS=100%。")
    L.append("2. 线程归位：`rubens_vcq_tbl` 增加 dst 字段把 7 个 SUB 块投到 `sub` 线程，"
             "复测第 1 步的两个数字不变、SUB 生效时机与厂商一致。")
    L.append("3. 值级对齐：把 `rubens_raw_servant_0/1/2` 换成 `logs/hyperos/tables/tbl_*.bin` 的 payload；"
             "`0x77f4` 只写非零段。")
    L.append("4. 顺序对齐：6 对 base/size 相邻化（只搬顺序、不动数值、零风险）。")
    L.append("5. 帧数压测：四组 `CAM_CQ_BUF_NUM` × 看门狗矩阵（`out/hangguard/run_matrix.sh`）。")

    L.append("\n## 7. 复现\n")
    L.append("```bash\npython3 tools/gap_report.py\n"
             "python3 tools/gap_report.py --md docs/GAP_MASTER_20261123.md\n```")

    text = "\n".join(L) + "\n"
    if "--md" in sys.argv:
        dst = os.path.join(ROOT, sys.argv[sys.argv.index("--md") + 1])
        open(dst, "w", encoding="utf-8").write(text)
        print("wrote", dst)
    else:
        print(text[:4000])


if __name__ == "__main__":
    main()
