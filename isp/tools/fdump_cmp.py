#!/usr/bin/env python3
"""fdump_cmp.py —— 比较两个厂商 CQ Force Dump（.bin）的结构与内容差异。

用法: python3 tools/fdump_cmp.py a.bin b.bin [--verbose]

输出: 头字段差异、CQ 描述符集合差异（按 (page,reg,cnt)）、值差异分组、
      以及 frame_params / config_params / meta_in 的字节级差异统计。
纯 stdlib；dump 布局见 docs/HYPEROS_FDUMP_20261126.md（232 B 头 + 65536 CQ + meta + params）。
"""
import struct
import sys

HDR = 232


def parse(path):
    b = open(path, 'rb').read()
    assert b[:17].rstrip(b'\x00') == b'Camsys Force Dump', 'not a fdump: ' + path

    def u32(off):
        return struct.unpack_from('<I', b, off)[0]

    def u64(off):
        return struct.unpack_from('<Q', b, off)[0]

    h = {
        'sequence': u32(80), 'header_size': u32(84),
        'payload_offset': u32(88), 'payload_size': u32(92),
        'cq_dump_buf_offset': u32(104), 'cq_size': u32(108), 'cq_iova': u64(112),
        'cq_desc_offset': u32(120), 'cq_desc_size': u32(124),
        'sub_cq_desc_offset': u32(128), 'sub_cq_desc_size': u32(132),
        'meta_in_offset': u32(136), 'meta_in_size': u32(140),
        'frame_dump_offset': u32(208), 'frame_dump_size': u32(212),
        'config_dump_offset': u32(216), 'config_dump_size': u32(220),
        'used_stream_num': u32(224),
    }
    # CQ 描述符：12 B {u32 ctrl; u64 values_iova}
    descs = []
    off = h['cq_dump_buf_offset'] + h['cq_desc_offset']
    end = off + h['cq_desc_size']
    cq_base = h['cq_iova']
    while off + 12 <= end:
        ctrl, iova = struct.unpack_from('<IQ', b, off)
        if ctrl & 0x6000000 == 0x6000000:      # END
            break
        cnt = ((ctrl >> 16) & 0x1f) + 1
        reg = ctrl & 0xffff
        page = (ctrl >> 27) & 0x1f
        voff = iova - cq_base
        # values 可能不在本 dump 的 CQ 块内（外部表/另一块 buffer），此时偏移会越界；
        # 记录为 None 表示"值在别处"，不要把整个比对打断。
        vals = None
        if 0 <= voff and h['cq_dump_buf_offset'] + voff + 4 * cnt <= len(b):
            vals = list(struct.unpack_from('<%dI' % cnt, b,
                                           h['cq_dump_buf_offset'] + voff))
        descs.append((page, reg, cnt, tuple(vals) if vals is not None else None))
        off += 12
    return h, descs, b


def compare(a, bpath, verbose=False):
    ha, da, ba = parse(a)
    hb, db, bb = parse(bpath)
    print('== 头字段 ==')
    for k in ha:
        if ha[k] != hb[k]:
            print(f'  {k}: {ha[k]:#x} -> {hb[k]:#x}')
    print(f'  描述符数: {len(da)} vs {len(db)}')

    sa = {(p, r, c) for p, r, c, _ in da}
    sb = {(p, r, c) for p, r, c, _ in db}
    print('== 描述符集合差 ==')
    print('  只在 A:', len(sa - sb), sorted(sa - sb)[:8])
    print('  只在 B:', len(sb - sa), sorted(sb - sa)[:8])

    ma = {(p, r, c): v for p, r, c, v in da}
    mb = {(p, r, c): v for p, r, c, v in db}
    same = diffval = 0
    diffs = []
    for k in sorted(sa & sb):
        if ma[k] == mb[k]:
            same += 1
        else:
            diffval += 1
            diffs.append((k, ma[k], mb[k]))
    print(f'== 共同描述符 {len(sa & sb)}: 值相同 {same} / 值不同 {diffval} ==')
    for k, x, y in diffs[:15]:
        print(f'  page{k[0]} 0x{k[1]:05x} cnt={k[2]}: {x} -> {y}')
    if len(diffs) > 15:
        print(f'  …另 {len(diffs)-15} 条')

    for name, ko, ks in (('frame_params', 'frame_dump_offset', 'frame_dump_size'),
                         ('config_params', 'config_dump_offset', 'config_dump_size'),
                         ('meta_in', 'meta_in_offset', 'meta_in_size')):
        oa, sa_ = ha[ko], ha[ks]
        ob, sb_ = hb[ko], hb[ks]
        xa = ba[oa:oa + sa_]
        xb = bb[ob:ob + sb_]
        n = min(len(xa), len(xb))
        nd = sum(1 for i in range(n) if xa[i] != xb[i])
        print(f'== {name}: len {len(xa)} vs {len(xb)}, 不同字节 {nd} ({100.0*nd/max(n,1):.1f}%)')
    return 0


if __name__ == '__main__':
    if len(sys.argv) < 3:
        print(__doc__)
        sys.exit(2)
    sys.exit(compare(sys.argv[1], sys.argv[2], '--verbose' in sys.argv))
