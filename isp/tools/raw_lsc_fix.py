#!/usr/bin/env python3
"""Radial colour-shading (LSC) self-calibration for K50 RAW10 frames.

The delivered images show concentric colour rings because no lens-shading
correction is applied: raw R/G ratio falls from ~0.88 in the centre to ~0.26 at
the edge, B/G rises from ~0.95 to ~1.35.  This tool estimates a smooth radial
gain per channel from the frame itself, applies it, and writes a PPM.

Usage: raw_lsc_fix.py <raw.bin> <out.ppm> [--rows=N] [--stride=5040]
                      [--width=4000] [--gamma=2.2] [--profile]
                      [--lsc]      apply radial gain estimated from the frame
                      [--gray]     CFA-weighted luma only (most honest view)

Colour reconstruction is still incomplete: luma is clean but the chroma carries
concentric green/magenta rings that are NOT lens shading (the radial R/G and
B/G profiles are not monotone -- scene dominates), so they come from the CFA /
remosaic of this sensor mode.  --gray is the recommended deliverable until the
true CFA is known.
"""
import sys
import math

STRIDE = 5040
WIDTH = 4000
BPP = 10


def read_rows(path, rows, stride, width):
    """Yield rows of 10-bit samples (packed 4 px / 5 B)."""
    need = stride
    nbytes = ((width * BPP) + 7) // 8
    with open(path, "rb") as f:
        for r in range(rows):
            buf = f.read(need)
            if len(buf) < need:
                return
            out = []
            for i in range(0, nbytes - 4, 5):
                b0, b1, b2, b3, b4 = buf[i:i + 5]
                out.append((b0 << 2) | (b4 & 0x3))
                out.append((b1 << 2) | ((b4 >> 2) & 0x3))
                out.append((b2 << 2) | ((b4 >> 4) & 0x3))
                out.append((b3 << 2) | ((b4 >> 6) & 0x3))
            yield out[:width]


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    src, dst = sys.argv[1], sys.argv[2]
    rows = 3000
    stride = STRIDE
    width = WIDTH
    bin_size = 1
    gamma = 2.2
    want_profile = "--profile" in sys.argv
    for a in sys.argv[3:]:
        if a.startswith("--rows="):
            rows = int(a.split("=")[1])
        elif a.startswith("--stride="):
            stride = int(a.split("=")[1])
        elif a.startswith("--width="):
            width = int(a.split("=")[1])
        elif a.startswith("--bin-size="):
            bin_size = int(a.split("=")[1])
        elif a.startswith("--gamma="):
            gamma = float(a.split("=")[1])

    nbins = 48
    sums = [[0.0] * nbins for _ in range(2)]   # G, R  (B is measured too below)
    cnts = [[0] * nbins for _ in range(3)]
    acc = [[0.0] * nbins for _ in range(3)]
    cx, cy = width / 2.0, rows / 2.0
    rmax = math.hypot(cx, cy)

    # pass 1: radial profile of R, G, B (BGGR: even row = B G B G, odd = G R G R)
    for y, row in enumerate(read_rows(src, rows, stride, width)):
        for x in range(0, width - 1, 2):
            b = row[x]
            g1 = row[x + 1]
            if y % 2 == 0:
                ch = (2, 1)          # B, G
            else:
                ch = (1, 0)          # G, R
            rr = math.hypot(x - cx, y - cy) / rmax
            bi = min(nbins - 1, int(rr * nbins))
            acc[ch[0]][bi] += b
            cnts[ch[0]][bi] += 1
            acc[ch[1]][bi] += g1
            cnts[ch[1]][bi] += 1

    prof = []
    for c in range(3):
        p = [(acc[c][i] / cnts[c][i]) if cnts[c][i] else 0.0 for i in range(nbins)]
        # light smoothing to kill scene structure
        s = []
        for i in range(nbins):
            lo, hi = max(0, i - 2), min(nbins, i + 3)
            vals = [v for v in p[lo:hi] if v > 0]
            s.append(sum(vals) / len(vals) if vals else 0.0)
        prof.append(s)

    if want_profile:
        print("bin  R      G      B      R/G    B/G")
        for i in range(nbins):
            r, g, b = prof[0][i], prof[1][i], prof[2][i]
            if g <= 0:
                continue
            print("%2d  %6.1f %6.1f %6.1f  %.2f  %.2f" % (i, r, g, b, r / g, b / g))

    # gains: bring every radius back to the centre response.  NOTE: this is
    # only valid for a flat scene -- on real images the radial profile is
    # dominated by the scene itself, so LSC stays opt-in (--lsc).
    use_lsc = "--lsc" in sys.argv
    gain = []
    for c in range(3):
        ref = prof[c][0] or prof[c][1] or 1.0
        gg = []
        for i in range(nbins):
            v = prof[c][i]
            g_ = (ref / v) if v > 0 else 1.0
            if not use_lsc:
                g_ = 1.0
            gg.append(min(3.5, max(0.35, g_)))
        gain.append(gg)

    # demosaic at half resolution with LSC applied.
    # BGGR layout: even row = B G B G..., odd row = G R G R...
    #   B = even_row[x]      G = (even_row[x+1] + odd_row[x]) / 2
    #   R = odd_row[x+1]
    want_gray = "--gray" in sys.argv
    prev = None
    out_rows = []
    y_done = 0
    for y, row in enumerate(read_rows(src, rows, stride, width)):
        if y % 2 == 0:
            prev = row
            continue
        cur = row                      # odd row: G R G R
        line = []
        for x in range(0, width - 2, 2):
            rr = math.hypot(x - cx, y - cy) / rmax
            bi = min(nbins - 1, int(rr * nbins))
            b = prev[x] * gain[2][bi]
            g = ((prev[x + 1] + cur[x]) * 0.5) * gain[1][bi]
            r = cur[x + 1] * gain[0][bi]
            if want_gray:
                lum = (r + 2.0 * g + b) / 4.0
                line.append((lum, lum, lum))
            else:
                line.append((r, g, b))
        out_rows.append(line)
        y_done += 1

    # gentle 3x3 box filter (kills the LSB-banding rings on smooth gradients)
    sm = [[(0.0, 0.0, 0.0)] * len(out_rows[0]) for _ in out_rows]
    kr = [[0, 0, 0], [0, 0, 0]]
    for y, line in enumerate(out_rows):
        w = len(line)
        for x in range(w):
            ar = ag = ab = 0.0
            n = 0
            for dy in (-1, 0, 1):
                yy = y + dy
                if yy < 0 or yy >= len(out_rows):
                    continue
                ln = out_rows[yy]
                for dx in (-1, 0, 1):
                    xx = x + dx
                    if xx < 0 or xx >= w:
                        continue
                    r, g, b = ln[xx]
                    ar += r
                    ag += g
                    ab += b
                    n += 1
            sm[y][x] = (ar / n, ag / n, ab / n)
    out_rows = sm

    # 99.5th-percentile white point (robust against hot pixels)
    hist = [0] * 4096
    for line in out_rows:
        for (r, g, b) in line:
            for v in (r, g, b):
                hist[min(4095, int(v))] += 1
    total = sum(hist)
    cum = 0
    mx = 4095
    for v in range(4096):
        cum += hist[v]
        if total and cum >= total * 0.995:
            mx = max(1, v)
            break

    scale = 255.0 / (mx ** (1.0 / gamma)) if mx else 1.0

    import random
    random.seed(1234)
    h = len(out_rows)
    w = len(out_rows[0]) if h else 0
    with open(dst, "wb") as f:
        f.write(b"P6\n%d %d\n255\n" % (w, h))
        for line in out_rows:
            buf = bytearray()
            for (r, g, b) in line:
                for v in (r, g, b):
                    v = max(0.0, v)
                    q = (v ** (1.0 / gamma)) * scale + random.uniform(-0.5, 0.5)
                    buf.append(int(min(255.0, max(0.0, q))))
            f.write(bytes(buf))
    print("wrote %s (%dx%d)" % (dst, w, h))


if __name__ == "__main__":
    sys.exit(main())
