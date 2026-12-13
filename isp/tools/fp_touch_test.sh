#!/bin/bash
# fp_touch_test.sh (v2, 2026-10-09) -- two-phase real-finger test for the K50,
# driven from a konsole window inside the k50 Plasma/Wayland session.
#
# Phase 1 = ta_host.v88 in daemon mode: it cycles arm -> settle -> capture -> UP
#   at an operator-like pace (~2.9 s/round, the v78 lesson: below ~2 s the
#   trustlet answers every frame with TOO_FAST before the algorithm runs) and
#   needs NO keystrokes.  The user just presses the sensor for ~2 s, lifts, and
#   repeats; rounds that land while the finger is resting are real comparisons.
# Phase 2 = the proven interactive recipe (proven host + TA_PRESS) as a control:
#   rest the finger, press Enter yourself, hold until the lift prompt.
set -u

V88=/opt/goodixta/bin/ta_host.v88
PROVEN=/opt/goodixta/bin/ta_host
TA=/opt/goodixta/ta/goodixfp.ta
W=/home/k50
LOG1=$W/fp_touch_p1.log
LOG2=$W/fp_touch_p2.log
STATE=$W/fp_touch_p1.state

cnt() { local n; n=$(grep -ac "$1" "$2" 2>/dev/null); echo "${n:-0}"; }

pkill -x ta_host.v88 2>/dev/null
pkill -x ta_host 2>/dev/null
sleep 1
rm -f "$LOG1" "$LOG2" "$STATE"
clear

echo "=============================================================="
echo "  阶段 1/2 —— 免回车：摸传感器就行（约 50 秒）"
echo "--------------------------------------------------------------"
echo "  1. 手指按在机身右侧的指纹传感器上，按住约 2 秒"
echo "  2. 抬起，停 1 秒左右，再按下去"
echo "  3. 重复 8~10 次"
echo ""
echo "  不用按回车，不用输密码，什么都不用敲。"
echo "=============================================================="
echo "  准备好后按【回车】开始，然后马上开始按手指……"
read -r _

TA_STATE_FILE="$STATE" TA_ROUND_MS=1800 TA_ARM_SETTLE_MS=900 TA_VERBOSE_FRAMES=1 \
	GOODIXTA_QUIET=1 timeout 50 "$V88" "$TA" d >"$LOG1" 2>&1 &
P1=$!
for i in $(seq 1 50); do
	sleep 1
	printf '\r  %2d 秒 / 50   采集 %s 帧   命中 %s 次     ' \
		"$i" "$(cnt 'round=' "$LOG1")" "$(cnt 'MATCH #' "$LOG1")"
done
wait $P1 2>/dev/null
echo
M1=$(cnt 'MATCH #' "$LOG1")
echo "--------------------------------------------------------------"
printf '  真实指纹图 (status 0/1064): %s 帧\n' "$(grep -acE 'status=(0|1064) irq_type' "$LOG1" 2>/dev/null)"
printf '  空帧/太快 (status 1094)   : %s 帧\n' "$(grep -ac 'status=1094 irq_type' "$LOG1" 2>/dev/null)"
printf '  阶段 1 结果：采集 %s 帧，命中 %s 次\n' "$(cnt 'round=' "$LOG1")" "$M1"

if [ "${M1:-0}" -gt 0 ]; then
	echo
	echo "  >>> 阶段 1 已经命中：免回车路线成立，不用做阶段 2 了。"
else
	echo
	echo "=============================================================="
	echo "  阶段 2/2 —— 对照（proven 流程，最多 12 次）"
	echo "--------------------------------------------------------------"
	echo "  手指按在传感器上停稳约 1 秒，再按回车；"
	echo "  看到 lift / 抬起 的提示后，再把手指抬开。"
	echo "=============================================================="
	echo "  准备好后按【回车】开始……"
	read -r _
	echo
	TA_PRESS=1 TA_MIN_TPL=10 GOODIXTA_QUIET=1 \
		timeout 300 "$PROVEN" "$TA" auth 12 2>&1 | tee "$LOG2"
	M2=$(cnt 'MATCH! finger recognised' "$LOG2")
	echo
	echo "  --------------------------------------------------------------"
	printf '  阶段 2 结果：命中 %s / 12 次\n' "$M2"
fi

echo
echo "=============================================================="
echo "  日志：$LOG1"
echo "        $LOG2（阶段 2 未运行则没有）"
echo "  回到 DSH 里说一句结果就行（命中几次）。按回车关闭本窗口。"
echo "=============================================================="
read -r _
