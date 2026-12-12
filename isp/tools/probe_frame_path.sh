#!/bin/sh
# K50 帧率事实一次性采集
#
# 这个设备上每次上机都要付出一次重启（约 1-2% 电量，崩溃则 10%+），
# 所以不要一次只问一个问题。这个脚本在一次启动、一次 120 帧采集里，
# 把决定帧率模型所需的全部数字收集到一个文件里。
#
# 用法（在设备上）：
#   sh /root/probe_frame_path.sh            # 默认 120 帧
#   sh /root/probe_frame_path.sh 60         # 自定义帧数
# 结果写到 /tmp/probe_<时间戳>.txt，取回：scp k50:/tmp/probe_*.txt .
#
# 采集到的关键量及其含义：
#   FDCNT    mtk_camsys_frame_done 被调用次数   -> 硬件完成事件频率
#   APPCQ    apply_cq() 被调用次数              -> 每帧是否真的下发新 CQ
#   WAITREACH 进入 FBC settle 块的次数           -> 那块是否执行（已知：几乎不执行）
#   QD       心跳：sof/appl/comp/fdone/ccnt/...
#   ERROR    用户态被判 unwritten 的帧数         -> 直接对应"只写一个缓冲"
#
# 判读（2026-12-15 的模型）：
#   若 APPCQ ≈ 帧数  -> 每帧有独立 CQ，帧率应接近 SOF 频率；
#   若 APPCQ << 帧数  -> 硬件在反复执行**同一份** CQ，
#                       交付率 ≈ SOF频率 / 缓冲数（当前 30/8 = 3.75 fps）。

set -u
N="${1:-120}"

MODDIR=${MODDIR:-/root/pkg/mods}
OUT=/tmp/probe_$(date +%H%M%S).txt

# 生产参数必须沿用 onebutton.sh 里那一套（它是唯一验证过能出帧的配置），
# 在此基础上叠加诊断开关。只传诊断参数会让 boot_cam 走默认值，很可能一帧都出不来。
BASE_PARAMS=$(sed -n "s/^PARAMS=\"\(.*\)\"$/\1/p" /root/onebutton.sh 2>/dev/null | head -1)
if [ -z "${BASE_PARAMS:-}" ]; then
	echo "错误：没能从 /root/onebutton.sh 取到生产参数（PARAMS=... 那行）" >&2
	echo "      不要只带诊断参数去 boot_cam，那样不会出帧。" >&2
	exit 1
fi
echo "base params from onebutton.sh: ${#BASE_PARAMS} chars"

# 叠加诊断开关（p_qd/p_fdcnt 只影响日志）
PARAMS="$BASE_PARAMS p_qd=1 p_fdcnt=1 p_sof_rate=1"

echo "=== K50 frame-path probe ===" > "$OUT"
echo "date: $(date)" >> "$OUT"
echo "frames: $N" >> "$OUT"
echo "module: $(md5sum $MODDIR/mtk-cam-isp.ko 2>/dev/null | cut -d' ' -f1)" >> "$OUT"

echo "--- before: /proc/sys/kernel/printk ---" >> "$OUT"
head -1 /proc/sys/kernel/printk >> "$OUT"
echo 4 > /proc/sys/kernel/printk

echo "--- bringup ---" >> "$OUT"
MODDIR=$MODDIR STREAM=0 ISP_PARAMS="$PARAMS" sh /root/boot_cam.sh all >> "$OUT" 2>&1
echo "sensor driver lines: $(grep -c 'sensor driver' /tmp/probe_bringup 2>/dev/null)" >> "$OUT"

dmesg -c > /dev/null

echo "--- capture $N frames ---" >> "$OUT"
timeout $((N / 2 + 120)) /root/v4l2cap /dev/video4 "$N" 4000 3000 BG10 8 /tmp/probe_frame.bin \
	>> "$OUT" 2>&1

# 采集是否真的成功 —— 失败时安静地产出"没有数字"的探测比不跑更糟
if grep -q 'captured' "$OUT"; then
	echo "capture: $(grep 'captured' "$OUT" | tail -1)" >> "$OUT"
else
	echo "!! WARNING: no 'captured' line - this probe result is not usable" >> "$OUT"
	echo "!! WARNING: no 'captured' line - reboot cleanly and re-run" >&2
fi

sleep 1
echo "--- dmesg summary ---" >> "$OUT"
echo "FDCNT_lines: $(dmesg | grep -c 'RUBENS-FDCNT')" >> "$OUT"
echo "APPCQ_lines: $(dmesg | grep -c 'RUBENS-APPCQ')" >> "$OUT"
echo "WAITREACH_lines: $(dmesg | grep -c 'RUBENS-WAITREACH')" >> "$OUT"
echo "IMGROT_lines: $(dmesg | grep -c 'RUBENS-IMGROT')" >> "$OUT"
echo "FBCTO_lines: $(dmesg | grep -c 'K50-FBCTO')" >> "$OUT"
echo "notfound_lines: $(dmesg | grep -c 'not found!')" >> "$OUT"

echo "--- last FDCNT (call count) ---" >> "$OUT"
dmesg | grep 'RUBENS-FDCNT' | tail -3 >> "$OUT"
echo "--- last APPCQ (apply count) ---" >> "$OUT"
dmesg | grep 'RUBENS-APPCQ' | tail -3 >> "$OUT"
echo "--- last QD heartbeat ---" >> "$OUT"
dmesg | grep 'RUBENS-QD' | tail -2 >> "$OUT"
echo "--- last SOFRATE ---" >> "$OUT"
dmesg | grep 'RUBENS-SOFRATE' | tail -2 >> "$OUT"

echo "--- ERROR frames seen by userspace ---" >> "$OUT"
grep -c '\[ERROR\]' "$OUT" | sed 's/^/error_count: /' >> "$OUT"
grep 'frame skipped' "$OUT" | tail -2 >> "$OUT"

echo "=== done -> $OUT ==="
tail -1 "$OUT"
