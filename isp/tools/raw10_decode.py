#!/usr/bin/env python3
"""K50 RAW10 帧解码（纯 stdlib + zlib，不依赖 numpy/PIL）。

本机取到的 IMGO 帧是 4000x3000 BG10，但 V4L2 报的 bytesperline=8000 与真实
行距不符：**每行 stride = 5040 B（= p_imgo_stride），且每行只用到前 5000 B**
（4000 px x 10 bit / 8 = 5000 B），行尾 40 B 是 128B 对齐填充。按 8000 B/行解
会得到横向重复的伪影。

用法：
  ./raw10_decode.py FRAME.bin OUT.png [--rows N] [--stride 5040] [--width 4000]
  ./raw10_decode.py FRAME.bin --check        # 只打印统计（机器可读）

--check 输出（供 tools/verify_all.py 断言）：
  stride=5040 width=4000 rows_data=<有数据的行数> rows_full=<满行数>
  stats min=<..> max=<..> mean=<..>
"""
import argparse
import struct
import sys
import zlib

STRIDE = 5040
WIDTH = 4000


def decode_rows(buf, rows, stride=STRIDE, width=WIDTH):
    bpr = width * 10 // 8          # 5000 B of payload per row
    out = []
    for y in range(rows):
        o = y * stride
        raw = buf[o:o + bpr]
        if len(raw) < bpr:
            raw = raw + b"\0" * (bpr - len(raw))
        px = [0] * width
        for i in range(0, width, 4):
            g = raw[i // 4 * 5:i // 4 * 5 + 5]
            px[i] = (g[0] << 2) | ((g[4] >> 6) & 3)
            px[i + 1] = (g[1] << 2) | ((g[4] >> 4) & 3)
            px[i + 2] = (g[2] << 2) | ((g[4] >> 2) & 3)
            px[i + 3] = (g[3] << 2) | (g[4] & 3)
        out.append(px)
    return out


def count_rows(buf, stride=STRIDE, width=WIDTH):
    """Number of rows that carry any non-zero byte (frames cut short read as 0)."""
    bpr = width * 10 // 8
    n = 0
    for y in range(len(buf) // stride):
        o = y * stride
        if any(buf[o:o + bpr]):
            n += 1
    return n


def stats(rows):
    v = []
    for r in rows[::10]:
        v.extend(r[::10])
    v.sort()
    if not v:
        return 0, 0, 0.0
    return v[0], v[-1], sum(v) / len(v)


def to_png(path, rows, width):
    h, w = len(rows) // 2, width // 2
    B = [[0] * w for _ in range(h)]
    G = [[0] * w for _ in range(h)]
    R = [[0] * w for _ in range(h)]
    for Y in range(h):                       # RGGB, half resolution
        r0, r1 = rows[2 * Y], rows[2 * Y + 1]
        for X in range(w):
            R[Y][X] = r0[2 * X]
            G[Y][X] = (r0[2 * X + 1] + r1[2 * X]) // 2
            B[Y][X] = r1[2 * X + 1]

    def chan_stats(ch):
        v = sorted(x for r in ch[::20] for x in r[::20])
        return v[int(len(v) * 0.02)], v[int(len(v) * 0.98)]

    out = []
    for ch in (R, G, B):
        lo, hi = chan_stats(ch)
        sc = 255.0 / max(1, hi - lo)
        out.append([[max(0, min(255, int((ch[Y][X] - lo) * sc)))
                     for X in range(w)] for Y in range(h)])
    buf = bytearray()
    for Y in range(h):
        row = bytearray()
        for X in range(w):
            row += bytes((out[0][Y][X], out[1][Y][X], out[2][Y][X]))
        buf += b"\x00" + bytes(row)

    def chunk(t, data):
        c = t + data
        return (struct.pack(">I", len(data)) + c +
                struct.pack(">I", zlib.crc32(c) & 0xffffffff))

    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(bytes(buf), 6)))
        f.write(chunk(b"IEND", b""))
    return w, h


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("frame")
    ap.add_argument("out", nargs="?")
    ap.add_argument("--rows", type=int, default=0, help="decode this many rows (0 = all)")
    ap.add_argument("--stride", type=int, default=STRIDE)
    ap.add_argument("--width", type=int, default=WIDTH)
    ap.add_argument("--check", action="store_true", help="print statistics only")
    a = ap.parse_args()

    buf = open(a.frame, "rb").read()
    max_rows = len(buf) // a.stride
    n_data = count_rows(buf, a.stride, a.width)
    if a.check or not a.out:
        rows = decode_rows(buf, min(n_data, 200), a.stride, a.width)
        lo, hi, mean = stats(rows)
        print("stride=%d width=%d rows_data=%d rows_full=%d max_rows=%d"
              % (a.stride, a.width, n_data, n_data, max_rows))
        print("stats min=%d max=%d mean=%.1f (sampled)" % (lo, hi, mean))
        return 0
    rows = decode_rows(buf, a.rows or n_data, a.stride, a.width)
    lo, hi, mean = stats(rows)
    print("decoded rows=%d min=%d max=%d mean=%.1f" % (len(rows), lo, hi, mean))
    w, h = to_png(a.out, rows, a.width)
    print("wrote %s %dx%d" % (a.out, w, h))
    return 0


if __name__ == "__main__":
    sys.exit(main())
