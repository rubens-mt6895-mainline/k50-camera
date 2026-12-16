#!/usr/bin/env python3
"""逐块覆盖对照：厂商 CQ 表 ⇄ libccd 模块基址表 ⇄ 我方 composer 实际写出的块。

三份数据源全部离线：
  * logs/hyperos/tables/cq_template.txt   —— 真机 force-dump 解码出的厂商 MAIN/SUB 表
  * docs/ISP_MTK_CCD_REVERSE.md §4.5      —— libmtk_ccd.so .rodata 的模块寄存器基址表
  * logs/v3_live_*.log (RUBENS-CQD 行)    —— 我方驱动 p_cq_dump=1 打出的块清单

基址表口径（本工具已按实测订正）：
  表里每项 b 都是"isp 实例基址 + b"；b >= 0x20000 的项属于 CAM_YUV 孪生页，
  其页内偏移是 b - 0x20000。也就是同一个 0x20000 步长在 CCR 表里被当作
  "第二个 bank 的高位标记"，而不是页内偏移。

用法：
  ./cq_module_map.py                                  # 只做厂商表 ⇄ 模块表
  ./cq_module_map.py --ours logs/v3_live_page33v.log   # 加我方覆盖列
  ./cq_module_map.py --out docs/VENDOR_CQ_BLOCK_MAP.md

只读，不连设备。
"""
import argparse
import collections
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

MOD_RE = re.compile(r'^_(\w+)_base_arr\s*\((\d+)\)(.*)$')
BLK_RE = re.compile(r'^(\d+)\s+(p\d)\s+([0-9a-f]+)\s+cnt=\s*(\d+)')

# 已知的非模块块（不在 libccd 的模块基址表里，且不是漏项）
KNOWN_NON_MODULE = {
    (3, 0x0000): 'CAMCTL 寄存器文件（DB_EN/MOD5_EN…）',
    (3, 0x0060): 'CAMCTL_MISC（DB toggle）',
    (3, 0x00a4): 'SCQ 额度/状态',
    (3, 0x00cc): 'CQ 引擎控制',
    (3, 0x06c4): 'CQ_SUB_THR0_* 组',
    (3, 0x06d4): 'CQ_SUB_THR0_* 组',
    (5, 0x0000): 'CAM_YUV CAMCTL 寄存器文件',
    (5, 0x0060): 'CAM_YUV CAMCTL_MISC',
    (5, 0x00a4): 'CAM_YUV SCQ 额度/状态',
    (5, 0x0400): 'CAM_YUV CQ_EN',
    (5, 0x0460): 'CAM_YUV CQ 控制',
    (5, 0x0474): 'CAM_YUV CQ 控制',
}
LUT_EXTERNAL = {0x6000, 0x67fc, 0x6ff8, 0x77f4}


def parse_modules(doc_path):
    text = open(doc_path, encoding='utf-8').read()
    i = text.index('_CRP_base_arr')
    j = text.index('### 4.6', i)
    mods = collections.OrderedDict()
    cur = None
    for line in text[i:j].splitlines():
        m = MOD_RE.match(line)
        if m:
            cur = m.group(1)
            mods[cur] = [int(x, 16) for x in re.findall(r'0x[0-9a-f]+', m.group(3).split(';')[0])]
            mods[cur] += [int(x, 16) for x in re.findall(r'0x[0-9a-f]+', m.group(3).split(';')[1])] \
                if ';' in m.group(3) else []
            continue
        if cur and re.match(r'^\s+0x', line):
            mods[cur] += [int(x, 16) for x in re.findall(r'0x[0-9a-f]+', line.split(';')[0])]
        elif line.strip() and not line.startswith(' '):
            cur = None
    return mods


def module_windows(mods):
    """-> [(name, raw_base, page, page_offset)]，page 是 3 或 5。"""
    out = []
    for name, vals in mods.items():
        for b in vals:
            if b >= 0x20000:
                out.append((name, b, 5, b - 0x20000))
            else:
                out.append((name, b, 3, b))
    return out


def parse_template(path):
    blocks = []
    for line in open(path, encoding='utf-8'):
        m = BLK_RE.match(line)
        if m:
            blocks.append((int(m.group(2)[1]), int(m.group(3), 16), int(m.group(4))))
    return blocks


def classify(page, off, wins, window):
    best = None
    for name, raw, wpage, woff in wins:
        if page != wpage:
            continue
        d = off - woff
        if 0 <= d <= window and (best is None or d < best[1]):
            best = (name, d, raw)
    if best:
        return best[0], 'module +%#x (base %#06x)' % (best[1], best[2])
    if (page, off) in KNOWN_NON_MODULE:
        return '-', KNOWN_NON_MODULE[(page, off)]
    if off in LUT_EXTERNAL:
        return '-', '外部 LUT/系数值缓冲（值区在 0x9974 起）'
    return '-', '未归类'


def load_ours(path):
    if not path:
        return {}
    import cq_ours
    dumps = cq_ours.parse_log(path)
    return dumps[-1] if dumps else {}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tpl', default='logs/hyperos/tables/cq_template.txt')
    ap.add_argument('--mods', default='docs/ISP_MTK_CCD_REVERSE.md')
    ap.add_argument('--ours', default=None)
    ap.add_argument('--window', default='0x40')
    ap.add_argument('--out', default=None)
    a = ap.parse_args()
    win = int(a.window, 0)

    mods = parse_modules(a.mods)
    wins = module_windows(mods)
    blocks = parse_template(a.tpl)
    ours = load_ours(a.ours)

    rows = []
    for page, off, cnt in sorted(blocks):
        mod, note = classify(page, off, wins, win)
        if not ours:
            cov = '?'
        elif (page, off) not in ours:
            cov = 'MISSING'
        elif ours[(page, off)][0] != cnt:
            cov = 'CNT %d/%d' % (ours[(page, off)][0], cnt)
        else:
            cov = 'ok'
        rows.append((page, off, cnt, mod, note, cov))

    L = []
    w = L.append
    w('# 厂商 CQ 表逐块覆盖对照（离线生成）')
    w('')
    w('工具：`tools/cq_module_map.py`（只读，不连设备）。数据源：')
    w('')
    w('| 来源 | 文件 |')
    w('|---|---|')
    w('| 厂商 CQ 表（preview 稳态，seq 4475） | `logs/hyperos/tables/cq_template.txt` |')
    w('| 模块寄存器基址（libmtk_ccd.so `.rodata`） | `docs/ISP_MTK_CCD_REVERSE.md` §4.5（%d 模块 / %d 窗口） |'
      % (len(mods), len(wins)))
    if a.ours:
        w('| 我方 composer 实写块（`p_cq_dump=1`） | `%s` |' % a.ours)
    w('')
    w('判据：块 `(page, off)` 若落在某模块窗口 `[off_w, off_w+%#x]` 内即归为该模块；' % win)
    w('基址表中 `>= 0x20000` 的项属于 CAM_YUV 孪生页，页内偏移为 `b - 0x20000`（已按实测订正）。')
    w('')
    w('**已知局限**：这张基址表只覆盖 %d 个模块 / %d 个窗口（libccd `.rodata` 里解出来的全部），' % (len(mods), len(wins)))
    w('而 `LSC / AA / AWB / AF / PD / LTM / TG / CAMCTL_R1..R23` 等模块的基址**不在**这张表里；')
    w('所以「未归类」不等于「不该写」，只表示基址表里没有它的窗口。')
    w('')

    by_page = collections.defaultdict(list)
    for r in rows:
        by_page[r[0]].append(r)
    for page in sorted(by_page):
        rs = by_page[page]
        n_mod = sum(1 for r in rs if r[3] != '-')
        w('## page %d：%d 块，其中模块窗口 %d 块' % (page, len(rs), n_mod))
        w('')
        w('| # | off | cnt | 模块 | 说明 | 我方 |')
        w('|---:|---|---:|---|---|---|')
        for i, (pg, off, cnt, mod, note, cov) in enumerate(rs, 1):
            w('| %d | %#06x | %d | %s | %s | %s |' % (i, off, cnt, mod, note, cov))
        w('')

    if ours:
        import vcq_replay as R
        main, sub = R.split_template(R.parse_template(a.tpl))
        vset = {(b['pg'], b['off']) for b in main + sub}
        ours_raw = {k for k in ours if k[0] in (3, 5)}   # 丢掉 END 描述符（page 0）
        ourset = ours_raw & vset
        miss = [k for k in vset if k not in ourset]
        extra = sorted(ours_raw - vset)
        m3 = [b for b in main if b['pg'] == 3]
        m5 = [b for b in main if b['pg'] == 5]
        w('## 汇总')
        w('')
        w('| 分类 | 厂商 | 我方 | 缺 | 多 |')
        w('|---|---:|---:|---:|---:|')
        for label, bl in (('MAIN page 3（RAW 本体）', m3), ('MAIN page 5（CAM_YUV 孪生）', m5),
                          ('SUB 线程块', sub)):
            keys = {(b['pg'], b['off']) for b in bl}
            have = len(keys & ourset)
            xpage = 3 if label.startswith('MAIN page 3') else (5 if 'page 5' in label else -1)
            nx = 0 if xpage == -1 else sum(1 for k in extra if k[0] == xpage)
            w('| %s | %d | %d | %d | %d |' % (label, len(bl), have, len(keys) - have, nx))
        w('')
        w('- 我方共写出 %d 条描述符：其中 %d 块命中厂商表、%d 块是厂商表里没有的（下方 extra）。'
          % (len(ours_raw), len(ourset), len(extra)))
        if extra:
            w('- extra：%s' % ' '.join('p%d %#06x' % k for k in extra))
        w('- 缺失里属于「模块窗口」的 %d 块，非模块（CAMCTL/CQ/LUT/未归类）%d 块'
          % (sum(1 for r in rows if (r[0], r[1]) in miss and r[3] != '-'),
             sum(1 for r in rows if (r[0], r[1]) in miss and r[3] == '-')))
        w('- 缺失所涉模块：%s'
          % ', '.join(sorted({r[3] for r in rows if (r[0], r[1]) in miss and r[3] != '-'})))
        w('')

    # 未被任何块覆盖的模块窗口
    cov_pairs = {r[3] for r in rows}
    w('## 厂商本帧 CQ 表从未触及的模块窗口')
    w('')
    w('这些模块 libccd 有能力编程（基址在表里），但 preview 稳态 CQ 表没有任何块落在其窗口内——')
    w('在本场景下要么被 bypass，要么参数由 CCU 固件/AA 表另写。')
    w('')
    w('```')
    for name in mods:
        if name not in cov_pairs:
            w('_%s_base_arr  %s' % (name, ' '.join('%#06x' % b for b in mods[name])))
    w('```')

    out = '\n'.join(L) + '\n'
    if a.out:
        open(a.out, 'w', encoding='utf-8').write(out)
        print('wrote', a.out)
    else:
        print(out)


if __name__ == '__main__':
    sys.exit(main())
