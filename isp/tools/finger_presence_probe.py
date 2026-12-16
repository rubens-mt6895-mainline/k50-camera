#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""K50 指纹"手指在位"信号探针。

目的：判断 GPIO136（goodix 指纹中断脚，IRQ 98 mt-eint）上的信号能否区分
"有手指 / 无手指"，从而让录入与解锁自动化，不再需要用户按回车。

已知事实（2026-10-07 实测）：
  * 空手静置时 IRQ 98 以约 50 Hz 持续增长 -> 线上有稳定振荡（浮空/工频噪声）。
  * 原厂固件能识别"按没按手指"，所以硬件信号存在，只是我们的输入通道被污染。

本探针每秒输出一行：边沿速率（edges/s）+ 电平占空（level%）。
  无手指（噪声）：edges/s ≈ 50，level% ≈ 50
  有手指（若线被传感器拉成稳定电平）：edges/s → 0，level% → 0 或 100

用法：
  finger-presence-probe [秒数]      # 默认 60 秒，Ctrl+C 可提前结束
"""

import os
import re
import sys
import time

IRQ_FILE = "/proc/interrupts"
LEVEL_FILE = "/sys/bus/spi/devices/spi0.0/finger"

IDLE_RATE = 20.0   # edges/s >= 此值 => 判为"无手指/噪声"
TOUCH_RATE = 5.0   # edges/s <= 此值 => 判为"有手指/线被拉稳"


def c(code, s):
    if not sys.stdout.isatty():
        return s
    return "\033[%sm%s\033[0m" % (code, s)


def irq_count():
    """返回 goodix 指纹中断的累计计数，找不到返回 None。"""
    try:
        with open(IRQ_FILE) as f:
            for line in f:
                if "spi0.0" in line or ("mt-eint" in line and "136" in line):
                    m = re.match(r"\s*(\d+):\s+(\d+)", line)
                    if m:
                        return int(m.group(2))
    except OSError as e:
        sys.stderr.write("读 %s 失败: %s\n" % (IRQ_FILE, e))
    return None


def level_raw():
    try:
        with open(LEVEL_FILE) as f:
            return f.read().strip()
    except OSError:
        return "?"


def window(sec=1.0, step=0.013):
    # 采样步长刻意取非整数倍（空手时线以约 25 Hz 振荡，50 Hz 采样会锁相，
    # 电平读数会恒为 1 而完全失真）。
    c0 = irq_count()
    ones = 0
    n = 0
    t_end = time.time() + sec
    while True:
        now = time.time()
        if now >= t_end:
            break
        v = level_raw()
        n += 1
        if v in ("1", "0x1"):
            ones += 1
        time.sleep(step)
    c1 = irq_count()
    if c0 is None or c1 is None:
        return None, None
    rate = (c1 - c0) / sec
    pct = (ones / n * 100.0) if n else -1.0
    return rate, pct


def classify(rate, pct):
    if rate is None:
        return "?"
    if rate <= TOUCH_RATE:
        return "TOUCH"
    if rate >= IDLE_RATE:
        return "IDLE"
    return "MID"


def main():
    total = float(sys.argv[1]) if len(sys.argv) > 1 else 60.0
    print("=" * 68)
    print(" K50 指纹 手指在位信号探针（IRQ 98 mt-eint 136 / spi0.0）")
    print("=" * 68)
    print(" 请在下面这段时间里做几次「按住传感器约 3 秒 -> 抬开约 3 秒」")
    print(" 目标：看按住时 边沿速率 是否从 ~50/s 掉到 ~0/s")
    print("-" * 68)

    c0 = irq_count()
    if c0 is None:
        print(c("31", "找不到指纹中断行（/proc/interrupts 里没有 spi0.0 / mt-eint 136）"))
        return 2
    print(" 初始中断计数: %d，初始电平: %s" % (c0, level_raw()))
    print("-" * 68)

    t0 = time.time()
    prev_state = None
    transitions = []
    rows = []
    try:
        while True:
            elapsed = time.time() - t0
            if elapsed >= total:
                break
            rate, pct = window(1.0)
            state = classify(rate, pct)
            if rate is None:
                print(" 读取中断计数失败，退出")
                return 2
            rows.append((elapsed, rate, pct, state))
            tag = {"TOUCH": "TOUCH", "IDLE": "IDLE ", "MID": "MID  ", "?": "?    "}[state]
            print("  t=%5.1fs  edges/s=%6.1f  level=%5.1f%%  [%s]" % (elapsed, rate, pct, tag))
            if state != prev_state and state in ("TOUCH", "IDLE"):
                if prev_state is not None:
                    transitions.append((elapsed, prev_state, state, rate, pct))
                    arrow = "%s -> %s" % (prev_state, state)
                    if state == "TOUCH":
                        msg = ">>> t=%5.1fs  检测到「手指已按下」（速率降到 %.1f/s，电平 %.0f%%）" % (
                            elapsed, rate, pct)
                        print(c("1;32", msg))
                    else:
                        msg = ">>> t=%5.1fs  检测到「手指已抬开」（速率回到 %.1f/s，电平 %.0f%%）" % (
                            elapsed, rate, pct)
                        print(c("1;33", msg))
                    sys.stdout.flush()
                prev_state = state
    except KeyboardInterrupt:
        print("\n 被 Ctrl+C 中断")

    print("-" * 68)
    print(" 统计：共 %d 个 1 秒窗口" % len(rows))
    if rows:
        rates = [r[1] for r in rows]
        print(" 边沿速率 min=%.1f  max=%.1f  平均=%.1f" % (min(rates), max(rates), sum(rates) / len(rates)))
    print(" 观察到的状态转换 %d 次" % len(transitions))
    for (el, a, b, rate, pct) in transitions:
        print("   t=%5.1fs  %s -> %s  (rate=%.1f/s level=%.0f%%)" % (el, a, b, rate, pct))
    print("-" * 68)
    if transitions:
        print(c("1;32", " 结论：信号可以区分手指在位 -> 可以在 helper 里实现自动采集 "))
    else:
        print(c("31", " 结论：本次没观察到速率/电平的明显变化"))
        print("       如果按住确实超过 3 秒，则这个通道不能用来判断在位，")
        print("       需要改走：内核 pinctrl/DTB 修（加去抖/换偏置）或 TA 的 DETECT（纯 SPI）。")
    print("=" * 68)
    return 0


if __name__ == "__main__":
    sys.exit(main())
