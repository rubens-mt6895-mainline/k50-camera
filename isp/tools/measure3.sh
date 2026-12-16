#!/bin/bash
# 三次重复测量，报告全部结果并标注"快峰/慢峰"
#
# 为什么需要它：同一份二进制、同样的参数，实测用时相差 40 倍
# （12/12 用 6 s，与 5/5 用 242 s）。单次测量不可信，
# 这一整轮调查里多次"结论反复"都是这个双峰行为造成的。
#
# 用法（在主机上）：
#   ./tools/measure3.sh                      # 默认 12 帧，跑 3 次
#   ./tools/measure3.sh 12 5                 # 12 帧，跑 5 次
#   NPARAM="p_fbc_hi=5" ./tools/measure3.sh  # 追加/覆盖驱动参数
#
# 判读：
#   用时 ≈ 5–10 s   -> 快峰
#   用时 ≈ 240 s    -> 慢峰（帧几乎不完成）
#   RESULT=FAIL     -> 0 帧，也要当作"本次落在慢峰或更差"，先重跑再说
#
# 输出末尾给出三次的 fps 列表与峰值分布，便于判断参数是否真的有影响。

set -u
N="${1:-12}"
REP="${2:-3}"
EXTRA="${NPARAM:-}"
OB=/root/onebutton.sh

echo "重复 $REP 次，每次 $N 帧；额外参数: ${EXTRA:-无}"
echo "----------------------------------------"

FAST=0
SLOW=0
FAIL=0
LIST=""

i=1
while [ "$i" -le "$REP" ]; do
	# 每次干净重启，避免残留状态
	ssh k50 'sync; echo 1 > /proc/sys/kernel/sysrq; echo b > /proc/sysrq-trigger' >/dev/null 2>&1
	sleep 50
	for _ in $(seq 1 25); do
		ssh -o ConnectTimeout=5 -o BatchMode=yes k50 true 2>/dev/null && break
		sleep 8
	done
	ssh k50 'echo "backlight:0|0" > /sys/kernel/debug/mtkfb 2>/dev/null; echo 4 > /proc/sys/kernel/printk'

	if [ -n "$EXTRA" ]; then
		P=$(ssh k50 "sed -n 's/^PARAMS=\"\\(.*\\)\"\$/\\1/p' $OB | head -1")
		for kv in $EXTRA; do
			k=${kv%%=*}
			P=$(echo "$P" | tr ' ' '\n' | grep -v "^$k=" | paste -sd' ')
			P="$P $kv"
		done
		ssh k50 "MODDIR=/root/pkg/mods STREAM=0 ISP_PARAMS='$P' sh /root/boot_cam.sh all >/tmp/m3.bringup 2>&1" >/dev/null 2>&1
		LINE=$(ssh k50 "timeout 300 /root/v4l2cap /dev/video4 $N 4000 3000 BG10 8 2>&1 | tail -1" 2>/dev/null)
	else
		LINE=$(ssh k50 "sh $OB $N /tmp 2>&1 | tail -2 | tr '\n' ' '" 2>/dev/null)
	fi

	echo "[$i/$REP] $LINE"
	case "$LINE" in
	*PASS*)  case "$LINE" in
		*fps*) FPS=$(echo "$LINE" | sed -n 's/.*(\([0-9.]*\) fps).*/\1/p') ;;
		*) FPS="" ;;
		esac
		# 用 fps 判定，而不是用时（不同帧数下用时不可比）
		if [ -n "${FPS:-}" ]; then
			FASTV=$(awk "BEGIN{print ($FPS >= 2.0)}")
			if [ "$FASTV" = "1" ]; then FAST=$((FAST+1)); else SLOW=$((SLOW+1)); fi
		else
			SLOW=$((SLOW+1))
		fi ;;
	*) FAIL=$((FAIL+1)) ;;
	esac
	LIST="$LIST\n  [$i] $LINE"
	i=$((i+1))
done

echo "----------------------------------------"
echo -e "全部结果:$LIST"
echo
echo "快峰=$FAST  慢峰=$SLOW  失败=$FAIL"
if [ "$FAST" -gt 0 ] && [ "$SLOW" -gt 0 ]; then
	echo "!! 本次出现了两种峰值 —— 任何单次比较都无效，请看分布而不是某一次。"
fi
