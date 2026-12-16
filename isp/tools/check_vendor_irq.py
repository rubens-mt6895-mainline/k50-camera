#!/usr/bin/env python3
"""校验厂商 HyperOS 离线 dmesg 里的逐帧 IRQ 真值：
厂商每帧必带 FRAME_DONE(irq_type 8)，用来证明我方坏 boot 的 fdone==0
不是"中断偶发丢失"，而是完成路径未启动。

见 docs/INTEN_WC_NEGATIVE_20261129.md §5。
"""
import collections
import re
import sys

LOG = 'logs/hyperos/flow/dmesg_stream.txt'
DEV = 'mtk-cam raw 1a030000.cam_raw_a:'


def main() -> int:
    ev = []
    with open(LOG, errors='replace') as fh:
        for line in fh:
            if DEV not in line:
                continue
            m = re.search(r'irq_type (\d+), req:(\d+)/(\d+)', line)
            if m:
                ev.append((int(m.group(1)), int(m.group(2)), int(m.group(3))))

    if not ev:
        print('FAIL: 日志里没有厂商 IRQ 记录 %s' % LOG)
        return 1

    counts = collections.Counter(t for t, _, _ in ev)
    byreq = collections.defaultdict(set)
    for t, _a, b in ev:
        byreq[b].add(t)
    frames = len(byreq)
    full = sum(1 for v in byreq.values() if v == {1, 2, 4, 8})

    print('frames=%d full=%d irq8=%d irq_counts=%s'
          % (frames, full, counts[8], dict(sorted(counts.items()))))

    if counts[8] < frames - 2:
        print('FAIL: FRAME_DONE(8) 缺失过多（%d 帧仅 %d 次）' % (frames, counts[8]))
        return 1
    if full < frames - 2:
        print('FAIL: 整帧 IRQ 集合 {1,2,4,8} 不齐（%d/%d）' % (full, frames))
        return 1

    print('VENDOR-IRQ-OK')
    return 0


if __name__ == '__main__':
    sys.exit(main())