#!/usr/bin/env python3
"""pd_phase.py —— 从一帧 PD 数据里算相位差（PDAF 的核心一步）

用法:
    ./pd_phase.py PDMODE.bin --geom 4000x3000 [--bits 10|12] [--stride N]
    ./pd_phase.py --selftest                 # 用合成数据自检算法

背景（见 docs/CAMSV_3A_PDAF.md §11）:
    IMX582/586 把 PD 数据放在**独立的 MIPI 虚拟通道 VC2、DT=0x36（10-bit）**，
    不是主图的 raw 里。所以这个工具吃的是「PD 通道解出来的那种帧」，
    不是我们现在的 4000x3000 主图。

几何来自厂商源码 imgsensor_pd_info[0]（4000x3000 模式）:
    offset (17,12) pitch (8,16) 每块 8 对 496x186 块
    L: (20,13)(18,15)(22,17)(24,19)(20,21)(18,23)(22,25)(24,27)
    R: (19,13)(17,15)(21,17)(23,19)(19,21)(17,23)(21,25)(23,27)

输出的相位是「剖面位移」，单位是块（block）。正数表示 R 相对 L 向右偏，
对应一种离焦方向；具体换算成 DAC 步长需要实测标定（上机做）。
"""
import argparse, statistics, sys

POSL = [(20,13),(18,15),(22,17),(24,19),(20,21),(18,23),(22,25),(24,27)]
POSR = [(19,13),(17,15),(21,17),(23,19),(19,21),(17,23),(21,25),(23,27)]
OFFX, OFFY = 17, 12
PITCHX, PITCHY = 8, 16
NBX, NBY = 496, 186


def read_px(buf, x, y, stride, bits):
    """12-bit: 2 px / 3 bytes；10-bit: 4 px / 5 bytes。"""
    if bits == 12:
        off = y * stride + (x * 3) // 2
        b = buf[off:off+3]
        if len(b) < 3:
            return 0
        return (b[0] | ((b[1] & 0x0F) << 8)) if (x & 1) == 0 else ((b[1] >> 4) | (b[2] << 4))
    else:  # 10-bit packed, 4 bytes per 5 pixels
        grp, idx = divmod(x, 4)
        off = y * stride + grp * 5
        b = buf[off:off+5]
        if len(b) < 5:
            return 0
        w = b[0] | (b[1] << 8) | (b[2] << 16) | (b[3] << 24) | (b[4] << 32)
        return (w >> (idx * 10)) & 0x3FF


def build_profiles(buf, stride, bits, stepx=4, stepy=8, roi=(0.25, 0.75)):
    bx0 = int(NBX * roi[0]); bx1 = int(NBX * roi[1])
    by0 = int(NBY * roi[0]); by1 = int(NBY * roi[1])
    cols = list(range(bx0, bx1, stepx))
    rows = list(range(by0, by1, stepy))
    if not cols or not rows:
        return [], []
    L = [0.0] * len(cols)
    R = [0.0] * len(cols)
    for by in rows:
        for k, bx in enumerate(cols):
            L[k] += sum(read_px(buf, px + bx * PITCHX, py + by * PITCHY, stride, bits)
                        for px, py in POSL)
            R[k] += sum(read_px(buf, px + bx * PITCHX, py + by * PITCHY, stride, bits)
                        for px, py in POSR)
    return [v / len(rows) for v in L], [v / len(rows) for v in R]


def best_shift(L, R, max_shift=8):
    n = len(L)
    if n < 2 * max_shift + 4:
        return 0, 0.0
    mL, mR = statistics.mean(L), statistics.mean(R)
    a = [v - mL for v in L]
    b = [v - mR for v in R]

    def corr(s):
        lo, hi = max(0, -s), min(n, n - s)
        if hi - lo < 10:
            return -2.0
        x = a[lo:hi]
        y = b[lo + s:hi + s]
        mx, my = statistics.mean(x), statistics.mean(y)
        num = sum((p - mx) * (q - my) for p, q in zip(x, y))
        den = (sum((p - mx) ** 2 for p in x) * sum((q - my) ** 2 for q in y)) ** 0.5
        return num / den if den else -2.0

    scores = [(s, corr(s)) for s in range(-max_shift, max_shift + 1)]
    s, c = max(scores, key=lambda t: t[1])
    return s, c


def selftest():
    """合成一对只差已知位移的剖面，确认 best_shift 能找回来。"""
    import random
    random.seed(7)
    truth = 3
    base = [random.uniform(100, 900) + 400 * ((i // 4) % 2) for i in range(80)]
    L = base[:]
    R = [0.0] * 80
    for i in range(80):
        j = i + truth
        R[i] = base[j] if 0 <= j < 80 else 0.0
    s, c = best_shift(L, R, 8)
    # 约定：返回的 s 满足 R[i+s] ≈ L[i]。构造是 R[i] = L[i+truth]，
    # 代入得 R[i+s] = L[i+s+truth] = L[i] ⇒ s = -truth。
    want = -truth
    ok = (s == want)
    print(f"selftest: 注入 R[i]=L[i{truth:+d}] → 求得 s={s:+d}（期望 {want:+d}, 相关 {c:.4f}）  {'OK' if ok else 'FAIL'}")
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("file", nargs="?")
    ap.add_argument("--geom", default="4000x3000")
    ap.add_argument("--bits", type=int, default=10, choices=(10, 12))
    ap.add_argument("--stride", type=int, default=0)
    ap.add_argument("--maxshift", type=int, default=8)
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()

    if a.selftest:
        return selftest()
    if not a.file:
        ap.error("需要 PD 帧文件，或用 --selftest")

    w, h = (int(v) for v in a.geom.lower().split("x"))
    stride = a.stride or (w * a.bits + 7) // 8
    buf = open(a.file, "rb").read()
    need = stride * h
    if len(buf) < need:
        print(f"警告: 文件 {len(buf)} 字节 < 期望 {need}", file=sys.stderr)

    L, R = build_profiles(buf, stride, a.bits)
    if not L:
        print("ROI 为空，检查几何/尺寸", file=sys.stderr)
        return 2
    print(f"剖面点 {len(L)}  L均值 {statistics.mean(L):.1f}  R均值 {statistics.mean(R):.1f}")
    if abs(statistics.mean(L) - statistics.mean(R)) > 0.5 * max(statistics.mean(L), statistics.mean(R)):
        print("警告: L/R 均值差超过 50% —— 坐标或颜色通道可能不对（见 §7/§11）",
              file=sys.stderr)
    s, c = best_shift(L, R, a.maxshift)
    print(f"相位差 {s:+d} 块（相关 {c:.4f}）  = {s * 4 * PITCHX:+d} 原始像素（步长 4 块）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
