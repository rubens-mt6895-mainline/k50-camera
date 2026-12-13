#!/bin/bash
# fp_nokey_probe2.sh -- 免回车按压检测实验 4（带逐轮状态打印）
# 守护进程 TA_ROUND_MS=2000（接近人的节奏），三阶段：
#   A 无手指 20s  -> 基准：无手指时每轮返回什么
#   B 按住  35s   -> 关键：有手指时能否 frame=CAPTURED status=0 / get user id / MATCH
#   C 抬起  15s
#   D 按住  35s   -> 第二次机会（同一守护继续跑）
# 日志 /root/fp_nokey2.log（含 [mark] 时间戳）；窗口 /home/k50/fp_press_probe.txt
LOG=/root/fp_nokey2.log
OUT=/home/k50/fp_press_probe.txt
STATE=/tmp/goodix-fp.state

: >"$LOG"; : >"$OUT"; chmod 644 "$OUT"
w()   { printf '%s\n' "$*" >>"$OUT"; }
say() { printf '[mark %s] %s\n' "$(date +%H:%M:%S)" "$*" >>"$LOG"; }

systemctl stop goodix-fprintd 2>/dev/null
pkill -x ta_host.v89 2>/dev/null
pkill -x ta_host.v88 2>/dev/null
sleep 1
rm -f "$STATE"
cd /opt/goodixta || exit 1

w "=== 免回车按压检测实验 4（慢轮询守护 2 秒一轮 + 逐轮打印）==="
w ""
w "【A / 30 秒】先不要碰传感器（等它启动完）。"
say "PHASE_A start (no finger)"
TA_VERBOSE_FRAMES=1 TA_ROUND_MS=2000 TA_ARM_SETTLE_MS=1500 TA_LOG_LEVEL=3 \
	TA_STATE_FILE="$STATE" GOODIXTA_QUIET=1 \
	setsid /root/ta_host.v89 ta/goodixfp.ta d >>"$LOG" 2>&1 &
w "   启动中约 16 秒……"
sleep 30
say "PHASE_A end / PHASE_B start (finger DOWN)"
w ""
w ">>> 【B / 35 秒】现在把手指按住传感器别动，保持 35 秒 <<<"
for i in 25 15 5; do w "   按住中…… 还剩 ${i} 秒"; sleep 10; done
say "PHASE_B end / PHASE_C start (finger UP)"
w ""
w ">>> 【C / 15 秒】现在完全抬起手指 <<<"
sleep 15
say "PHASE_C end / PHASE_D start (finger DOWN again)"
w ""
w ">>> 【D / 35 秒】再按住一次传感器，保持 35 秒 <<<"
for i in 25 15 5; do w "   按住中…… 还剩 ${i} 秒"; sleep 10; done
say "PHASE_D end"
sleep 1
pkill -x ta_host.v89 2>/dev/null
echo "state file: $(cat "$STATE" 2>/dev/null || echo '(none)')" >>"$LOG"
w ""
w "=== 结束（没有录入/保存任何数据）==="
