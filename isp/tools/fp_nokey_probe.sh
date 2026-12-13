#!/bin/bash
# fp_nokey_probe.sh -- 免回车按压检测实验 3：
# 慢速轮询守护（3 秒一轮，接近人的节奏）跑三个阶段：
#   阶段 1 (40s) 无手指  -> 看 TA 无手指时报什么 irq_type
#   阶段 2 (25s) 按 住   -> 看是否出现 irq_type bit1 / 有效帧 / MATCH
#   阶段 3 (20s) 抬 起   -> 看抬起事件
# 日志 /root/fp_nokey.log（含 [mark] 时间戳）；窗口 /home/k50/fp_press_probe.txt
LOG=/root/fp_nokey.log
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

w "=== 免回车按压检测实验 3（慢轮询守护，3 秒一轮）==="
w ""
w "【阶段 1 / 30 秒】请先不要碰传感器。"
say "PHASE1 start (no finger)"
TA_ROUND_MS=3000 TA_ARM_SETTLE_MS=1500 TA_LOG_LEVEL=3 TA_STATE_FILE="$STATE" \
	GOODIXTA_QUIET=1 setsid /root/ta_host.v89 ta/goodixfp.ta d >>"$LOG" 2>&1 &
for i in 30 20 10; do
	w "   阶段 1 还剩 ${i} 秒（不要碰）"
	sleep 10
done
say "PHASE1 end / PHASE2 start (finger DOWN now)"
w ""
w ">>> 【阶段 2 / 20 秒】现在把手指按住传感器，保持 20 秒 <<<"
for i in 15 5; do
	w "   按住中…… 还剩 ${i} 秒"
	sleep 10
done
say "PHASE2 end / PHASE3 start (finger UP now)"
w ""
w ">>> 【阶段 3 / 20 秒】现在完全抬起手指，保持 20 秒 <<<"
w "   抬起中……"
sleep 20
say "PHASE3 end"
pkill -x ta_host.v89 2>/dev/null
echo "state file: $(cat "$STATE" 2>/dev/null || echo '(none)')" >>"$LOG"
w ""
w "=== 结束（没有录入/保存任何数据）==="
