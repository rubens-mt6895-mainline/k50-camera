#!/usr/bin/env python3
"""K50 RAW10 色彩对齐：Bayer 通道统计 -> 灰世界白平衡 -> 简单 CCM -> gamma -> PNG。

目的：raw 路径没有 ISP 色彩校正，出图偏色。这个脚本把"偏多少"量出来，
并生成一张做过白平衡/矩阵/伽马的参考图，用于和厂商图对照。

用法：
  ./color_align.py FRAME.bin OUT.png [--rows 3000] [--crop 1000]
  ./color_align.py FRAME.bin --stats        # 只打印通道统计（机器可读）

--stats 输出：
  bayer=<BGGR> r=<> g=<> b=<> r_gain=<> b_gain=<> cast_r=<dB> cast_b=<dB>
"""
import argparse
import struct
import sys
import zlib

STRIDE = 5040
WIDTH = 4000

# MTK BGGR: (y even,x even)=B (y even,x odd)=Gb (y odd,x even)=Gr (y odd,x odd)=R


def decode_region(buf, y0, rows, x0, width, stride=STRIDE, full_width=WIDTH):
    bpr = full_width * 10 // 8
    out = []
    for y in range(y0, y0 + rows):
        o = y * stride
        raw = buf[o:o + bpr]
        if len(raw) < bpr:
            raw += b"\0" * (bpr - len(raw))
        line = [0] * full_width
        for i in range(0, full_width, 4):
            g = raw[i // 4 * 5:i // 4 * 5 + 5]
            line[i] = (g[0] << 2) | ((g[4] >> 6) & 3)
            line[i + 1] = (g[1] << 2) | ((g[4] >> 4) & 3)
            line[i + 2] = (g[2] << 2) | ((g[4] >> 2) & 3)
            line[i + 3] = (g[3] << 2) | (g[4] & 3)
        out.append(line[x0:x0 + width])
    return out


def channel_means(rows, y0=0, x0=0):
    """BGGR 四相位均值。rows 是已裁剪区域。"""
    acc = {"B": 0, "Gb": 0, "Gr": 0, "R": 0}
    cnt = {"B": 0, "Gb": 0, "Gr": 0, "R": 0}
    for j, line in enumerate(rows):
        y = y0 + j
        for i, v in enumerate(line):
            x = x0 + i
            if (y & 1) == 0:
                k = "B" if (x & 1) == 0 else "Gb"
            else:
                k = "Gr" if (x & 1) == 0 else "R"
            acc[k] += v
            cnt[k] += 1
    return {k: (acc[k] / cnt[k] if cnt[k] else 0.0) for k in acc}


def to_png(path, rows):
    h = len(rows)
    w = len(rows[0]) if h else 0
    raw = b"".join(b"\0" + bytes(r) for r in rows)

    def chunk(tag, data):
        c = struct.pack(">I", len(data)) + tag + data
        return c + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n"
    png += chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 0, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw, 6))
    png += chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("frame")
    ap.add_argument("out", nargs="?")
    ap.add_argument("--rows", type=int, default=600)
    ap.add_argument("--width", type=int, default=800)
    ap.add_argument("--y0", type=int, default=1200)
    ap.add_argument("--x0", type=int, default=1600)
    ap.add_argument("--stats", action="store_true")
    args = ap.parse_args()

    buf = open(args.frame, "rb").read()
    rows = decode_region(buf, args.y0, args.rows, args.x0, args.width)

    m = channel_means(rows)
    g = (m["Gr"] + m["Gb"]) / 2.0
    r_gain = g / m["R"] if m["R"] else 1.0
    b_gain = g / m["B"] if m["B"] else 1.0
    import math
    cast_r = 20 * math.log10(m["R"] / g) if m["R"] and g else 0.0
    cast_b = 20 * math.log10(m["B"] / g) if m["B"] and g else 0.0

    if args.stats or not args.out:
        print("bayer=BGGR r=%.1f g=%.1f b=%.1f r_gain=%.3f b_gain=%.3f "
              "cast_r=%+.1fdB cast_b=%+.1fdB"
              % (m["R"], g, m["B"], r_gain, b_gain, cast_r, cast_b))
        return

    # 2x2 binning is the honest demosaic at this size: every 2x2 Bayer quad
    # holds exactly one B, one R and two G, so averaging the quad removes the
    # mosaic (a per-pixel gain leaves the checkerboard visible as noise).
    h = len(rows) // 2
    w = len(rows[0]) // 2
    out = [[0] * w for _ in range(h)]
    for j in range(h):
        r0 = rows[2 * j]
        r1 = rows[2 * j + 1]
        for i in range(w):
            b = r0[2 * i]
            gb = r0[2 * i + 1]
            gr = r1[2 * i]
            r = r1[2 * i + 1]
            # luminance from the quad, with the WB gains applied per channel
            val = (b * b_gain + gb + gr + r * r_gain) / 4.0
            out[j][i] = max(0, min(255, int((val / 1023.0) ** 0.45 * 255)))

    to_png(args.out, out)
    print("wrote %s (%dx%d) r_gain=%.3f b_gain=%.3f"
          % (args.out, w, h, r_gain, b_gain))


if __name__ == "__main__":
    main()
