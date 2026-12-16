#!/usr/bin/env python3
"""Average many frames to beat per-pixel noise, then compare idle vs press.

If the finger only touches part of the sensor, the averaged delta profile will be
localised; if the whole frame shifts (gain/offset), it will be flat.
"""
import os
import re
import statistics

D = "/mnt/d/K50-Debian/out/frames"
LOG = "/mnt/d/K50-Debian/out/pw_mix.log"
FRAME_RE = re.compile(r"t=(\d+)ms FRAME seq=(\d+) len=(\d+) mean=([\d.]+)")


def seq_means():
    out = {}
    with open(LOG, "rb") as f:
        for raw in f:
            m = FRAME_RE.search(raw.decode("latin-1"))
            if m:
                out[int(m.group(2))] = float(m.group(4))
    return out


def load(seq):
    with open(os.path.join(D, "f_%05d_mix.raw" % seq), "rb") as f:
        return f.read()


def avg_frames(seqs):
    acc = None
    for s in seqs:
        b = load(s)
        if acc is None:
            acc = [0] * len(b)
        for i, v in enumerate(b):
            acc[i] += v
    return [a / len(seqs) for a in acc]


def block_profile(vec, blk):
    return [sum(vec[i:i + blk]) / len(vec[i:i + blk]) for i in range(0, len(vec) - blk + 1, blk)]


def main():
    sm = seq_means()
    idle = [s for s, m in sm.items() if m > 136]
    press = [s for s, m in sm.items() if m < 120]
    print("idle frames=%d press frames=%d" % (len(idle), len(press)))
    ai = avg_frames(sorted(idle))
    ap = avg_frames(sorted(press))
    print("avg idle: mean=%.1f  avg press: mean=%.1f  delta=%.1f"
          % (sum(ai) / len(ai), sum(ap) / len(ap), (sum(ap) - sum(ai)) / len(ai)))
    for blk in (41, 205):
        bi = block_profile(ai, blk)
        bp = block_profile(ap, blk)
        d = [bp[k] - bi[k] for k in range(len(bi))]
        print("\nblock=%d bytes (%d blocks): delta avg=%.1f sd=%.1f min=%.1f max=%.1f"
              % (blk, len(d), sum(d) / len(d), statistics.pstdev(d), min(d), max(d)))
        # sparkline of delta, 1 char per block
        chars = " .:-=+*#%@"
        lo, hi = min(d), max(d)
        rng = (hi - lo) or 1
        line = "".join(chars[min(9, int((v - lo) / rng * 9.99))] for v in d)
        print("  delta map:", line)
        print("  first 8:", [round(x, 1) for x in d[:8]], " last 8:", [round(x, 1) for x in d[-8:]])
    # residual noise after averaging: sd across frames for one block
    seqs = sorted(idle)[:40]
    b0 = block_profile(load(seqs[0]), 205)
    per = []
    for s in seqs:
        per.append(block_profile(load(s), 205))
    sd_blocks = [statistics.pstdev([p[k] for p in per]) for k in range(len(b0))]
    print("\nsingle-frame block-mean sd (idle, %d frames): avg=%.2f min=%.2f max=%.2f"
          % (len(seqs), sum(sd_blocks) / len(sd_blocks), min(sd_blocks), max(sd_blocks)))
    print("expected drop from averaging %d frames: %.2f" % (len(seqs), (sum(sd_blocks) / len(sd_blocks)) / (len(seqs) ** 0.5)))


if __name__ == "__main__":
    main()
