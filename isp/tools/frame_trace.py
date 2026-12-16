#!/usr/bin/env python3
"""frame_trace.py — 从 dmesg 日志里还原"一帧走到哪一步断了"。

对着 out/isp_port 的调试打印做的离线分析器，不连设备、只读日志。
它把链路分成 5 个阶段，逐日志判定第一个断点：

  ① 组装供给  compose/TXRAW 有没有把 CQ 交出去（池空/无请求/停止）
  ② 应用      apply_cq() 是否真的写了 THR0（RUBENS-CQ apply）
  ③ CQ 执行   硬件有没有把 CQ 跑完（CQ_THR0_DONE / int6 / fseq 非零）
  ④ 帧完成   PASS1_DONE 有没有来（PASS1 位 / frm 计数）
  ⑤ 投递     frame done 事件 / vb2 出队（RUBENS-FD / RUBENS-DQ）

用法：
  tools/frame_trace.py logs/v3_live_full.log
  tools/frame_trace.py --md docs/FRAME_PIPELINE_MATRIX_YYYYMMDD.md logs/*.log
  tools/frame_trace.py --quiet logs/*.log          # 只出表格
"""
import argparse
import glob
import os
import re
import sys

# --- 正则 -------------------------------------------------------------------
RE_APPLY = re.compile(r"RUBENS-CQ apply: main=(0x[0-9a-f]+) size=(\d+)")
RE_TXRAW_SEQ = re.compile(r"RUBENS-TXRAW .*seq:(\d+)")
RE_TXRAW_CCD = re.compile(r"RUBENS-TXRAW CCD frame sent")
RE_REG = re.compile(
    r"RUBENS-REG t=(\d+) seq=(\d+)/(\d+).*?PASS1=([0-9a-f]+) INT6=([0-9a-f]+) "
    r"INT7=([0-9a-f]+) VF=([0-9a-f]+)")
RE_IRQCNT = re.compile(
    r"RUBENS-IRQCNT n=(\d+) stat=([0-9a-f]+) cq6=([0-9a-f]+) frm=(\d+)/(\d+)"
    r"(?: m5rq=([0-9a-f]+) m5rd=([0-9a-f]+) m6rq=([0-9a-f]+) m6rd=([0-9a-f]+))?")
RE_RAWEN = re.compile(r"RUBENS-RAWEN INT_EN=(0x[0-9a-f]+) INT_STAT=(0x[0-9a-f]+)")
RE_CQSTAT = re.compile(r"RUBENS-CQSTAT .*?fseq=([0-9a-f]+) int6=([0-9a-f]+)")
RE_CQD = re.compile(r"RUBENS-CQD")
RE_NOUPD = re.compile(r"CQ isn't updated")
RE_NOBUF = re.compile(r"no buffer update")
RE_FIFO = re.compile(r"msg fifo overflow")
RE_NOFREE = re.compile(r"no free buf")
RE_FD = re.compile(r"RUBENS-FD .*seq=(\d+)")
RE_DQ = re.compile(r"RUBENS-DQ ")
RE_ENQ = re.compile(r"RUBENS-ENQ ")
RE_SOF = re.compile(r"RUBENS-SOF |SOF_INT_ST, no buffer update")
RE_CQDROP = re.compile(r"\[SOF\] CQ drop")
RE_CQREARM = re.compile(r"RUBENS-CQREARM")
RE_INTSTAT = re.compile(r"RUBENS-INTSTAT")
RE_STATE = re.compile(r"RUBENS-SOF state_ret=(-?\d+) deq=(\d+)")


def analyse(path):
    d = {
        "file": os.path.basename(path),
        "apply": 0, "apply_last_size": None,
        "txraw_max_seq": None, "txraw_ccd": 0,
        "sof": 0, "cq_not_updated": 0, "no_buf_update": 0, "fifo_overflow": 0,
        "no_free_buf": 0, "cq_drop": 0, "cq_rearm": 0, "intstat": 0, "cqd": 0,
        "fd": 0, "dq": 0, "enq": 0,
        "reg_last": None, "irqcnt_last": None, "cqstat_last": None,
        "state_last": None,
        # 硬件侧真实证据
        "stat_seen": set(), "frm_max": 0, "cq6_max": 0,
        "m5rq_max": 0, "m6rq_max": 0, "stat_samples": 0,
    }
    with open(path, encoding="utf-8", errors="replace") as f:
        for ln in f:
            if "RUBENS" not in ln and "CQ isn't updated" not in ln \
                    and "no buffer update" not in ln and "msg fifo" not in ln \
                    and "no free buf" not in ln and "CQ drop" not in ln:
                continue
            if RE_APPLY.search(ln):
                d["apply"] += 1
                d["apply_last_size"] = int(RE_APPLY.search(ln).group(2))
            m = RE_TXRAW_SEQ.search(ln)
            if m:
                s = int(m.group(1))
                d["txraw_max_seq"] = max(d["txraw_max_seq"] or 0, s)
            if RE_TXRAW_CCD.search(ln):
                d["txraw_ccd"] += 1
            m = RE_REG.search(ln)
            if m:
                d["reg_last"] = {
                    "t": int(m.group(1)), "seq": (int(m.group(2)), int(m.group(3))),
                    "pass1": int(m.group(4), 16), "int6": int(m.group(5), 16),
                    "int7": int(m.group(6), 16), "vf": int(m.group(7), 16)}
            m = RE_IRQCNT.search(ln)
            if m:
                stat = int(m.group(2), 16)
                d["irqcnt_last"] = {
                    "n": int(m.group(1)), "stat": stat,
                    "cq6": int(m.group(3), 16),
                    "frm": (int(m.group(4)), int(m.group(5)))}
                d["stat_seen"].add(stat)
                d["stat_samples"] += 1
                d["frm_max"] = max(d["frm_max"], int(m.group(4)))
                d["cq6_max"] = max(d["cq6_max"], int(m.group(3), 16))
                if m.group(6):
                    d["m5rq_max"] = max(d["m5rq_max"], int(m.group(6), 16))
                    d["m6rq_max"] = max(d["m6rq_max"], int(m.group(8), 16))
            m = RE_RAWEN.search(ln)
            if m:
                d["stat_seen"].add(int(m.group(2), 16))
            m = RE_CQSTAT.search(ln)
            if m:
                d["cqstat_last"] = {"fseq": int(m.group(1), 16),
                                    "int6": int(m.group(2), 16)}
            m = RE_STATE.search(ln)
            if m:
                d["state_last"] = (int(m.group(1)), int(m.group(2)))
            if RE_SOF.search(ln):
                d["sof"] += 1
            if RE_NOUPD.search(ln):
                d["cq_not_updated"] += 1
            if RE_NOBUF.search(ln):
                d["no_buf_update"] += 1
            if RE_FIFO.search(ln):
                d["fifo_overflow"] += 1
            if RE_NOFREE.search(ln):
                d["no_free_buf"] += 1
            if RE_CQDROP.search(ln):
                d["cq_drop"] += 1
            if RE_CQREARM.search(ln):
                d["cq_rearm"] += 1
            if RE_CQD.search(ln):
                d["cqd"] += 1
            if RE_INTSTAT.search(ln):
                d["intstat"] += 1
            if RE_FD.search(ln):
                d["fd"] += 1
            if RE_DQ.search(ln):
                d["dq"] += 1
            if RE_ENQ.search(ln):
                d["enq"] += 1
    d["verdict"] = verdict(d)
    return d


def verdict(d):
    """返回 (阶段号, 结论)。只看"某阶段是否从未发生"，不看偶然出现的告警。

    语义提醒（血泪）：
      * RUBENS-REG 里的 PASS1 字段读的是 REG_CTL_SW_PASS1_DONE(0x00c8)，是**控制**寄存器，
        不代表帧完成，不能用它判断 PASS1_DONE。
      * RUBENS-IRQCNT 的 frm= 是 REG_FRAME_SEQ_NUM 硬件帧号，不是完成计数。
      * 帧完成只能看 INT_STAT 的 bit20(HW_PASS1_DON)/bit22(SW_PASS1_DON)，
        CQ 执行只能看 INT6_STATUS 的 CQ_THR0_DONE。
    """
    composed = (d["txraw_max_seq"] or 0) + d["txraw_ccd"]
    pass1_bit = 0x100000 | 0x400000          # HW/SW PASS1_DONE
    cq_done = bool(d["cq6_max"] or (d["reg_last"] and
                                    (d["reg_last"]["int6"] or d["reg_last"]["int7"])))
    pass1 = any(st & pass1_bit for st in d["stat_seen"]) or d["frm_max"] > 1
    fd = d["fd"] > 0

    if composed == 0 and d["apply"] == 0:
        extra = "；有 no free buf" if d["no_free_buf"] else ""
        return (1, "从未组装/应用（compose 返回 0 或无请求）" + extra)
    if d["apply"] == 0:
        return (2, "组装了但 apply_cq() 没写 THR0")
    if not cq_done:
        return (3, "CQ 已 apply（%d 次）但 INT6/CQ_THR0_DONE 从未置位 —— CQ 没被执行"
                % d["apply"])
    if not pass1:
        return (4, "CQ 跑完但 INT_STAT 从未出现 PASS1_DONE 位")
    if not fd:
        return (5, "PASS1_DONE 有了但 frame done 事件没投递")
    if d["dq"] == 0:
        return (5, "frame done 有了但 vb2 没出队")
    return (0, "整条链走通（本日志内无断点）")


def fmt_row(d):
    stats = ",".join("%08x" % x for x in sorted(d["stat_seen"])) or "-"
    return ("| `%s` | %s | %d | %s | %d | %d | %s | %d | %d | %d | %d | %d |"
            % (d["file"], d["verdict"][0] or "-", d["apply"],
               ("%d" % d["txraw_max_seq"]) if d["txraw_max_seq"] is not None else "-",
               d["frm_max"], d["cq6_max"], stats,
               d["cq_not_updated"], d["no_buf_update"], d["fifo_overflow"],
               d["no_free_buf"], d["dq"]))


HEADER = """| 日志 | 断点 | apply | compose seq | frm_max | cq6_max | INT_STAT 见过 | CQ未更新 | 无缓冲 | fifo溢出 | 池空 | dq |
|---|---|---|---|---|---|---|---|---|---|---|---|"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("logs", nargs="+")
    ap.add_argument("--md", metavar="OUT")
    ap.add_argument("--quiet", action="store_true")
    a = ap.parse_args()

    paths = []
    for p in a.logs:
        e = glob.glob(p)
        paths.extend(sorted(e) if e else [p])

    rows = [analyse(p) for p in paths]
    rows.sort(key=lambda r: (r["verdict"][0] or 9, r["file"]))

    lines = []
    for r in rows:
        lines.append(fmt_row(r))
        if a.quiet:
            print(fmt_row(r))
        else:
            print("%-40s [%s] %s" % (r["file"], r["verdict"][0] or "-", r["verdict"][1]))

    if a.md:
        order = {0: 0, 1: 1, 2: 2, 3: 3, 4: 4, 5: 5, "-": 9}
        with open(a.md, "w", encoding="utf-8") as f:
            f.write("# 帧流水线断点矩阵（自动生成）\n\n")
            f.write("生成：`tools/frame_trace.py --md %s ...`\n\n" % a.md)
            f.write("阶段含义：1 组装供给 / 2 apply_cq / 3 CQ 执行 / 4 PASS1_DONE / "
                    "5 事件投递（含 fifo 丢弃）。\n\n")
            f.write("列语义：`frm_max` = 硬件 `REG_FRAME_SEQ_NUM` 最大观测值（不是完成数）；"
                    "`cq6_max` = `INT6_STATUS` 最大观测值；`INT_STAT 见过` = 该日志里出现过的 "
                    "`INT_STAT` 取值集合（bit20=0x100000 HW_PASS1_DONE，bit22=0x400000 "
                    "SW_PASS1_DONE，bit8=SOF，bit0=VS）。\n\n")
            f.write(HEADER + "\n")
            for ln in sorted(lines, key=lambda s: order.get(
                    s.split("|")[2].strip(), 9)):
                f.write(ln + "\n")
            f.write("\n## 逐日志结论\n\n")
            for r in rows:
                f.write("- `%s` → **%s** %s\n"
                        % (r["file"], r["verdict"][0] or "0", r["verdict"][1]))
        print("wrote %s" % a.md)


if __name__ == "__main__":
    main()
