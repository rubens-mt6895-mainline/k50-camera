#!/bin/bash
# host_boot_regress.sh —— 从宿主机驱动 N 次重启并验证（宿主侧循环，设备侧只跑上电+抓帧）
#
#   ./tools/host_boot_regress.sh 3
#
# 每次：重启设备 → 等 SSH 回来 → 熄屏 → camsv_up.sh → 抓 20 帧验字节数 → 记录
set -u
N=${1:-3}
HOST=${HOST:-k50}
LOG=$(cd "$(dirname "$0")/.." && pwd)/logs/boot_regress_$(date +%m%d_%H%M).log
mkdir -p "$(dirname "$LOG")"
ok=0; bad=0

for i in $(seq 1 "$N"); do
	echo "=== boot $i / $N  ($(date '+%T'))" | tee -a "$LOG"
	ssh "$HOST" 'sync; echo 1 > /proc/sys/kernel/sysrq; echo b > /proc/sysrq-trigger' >/dev/null 2>&1
	sleep 50
	up=0
	for _ in $(seq 1 25); do
		ssh -o ConnectTimeout=5 -o BatchMode=yes "$HOST" true 2>/dev/null && { up=1; break; }
		sleep 8
	done
	if [ "$up" != 1 ]; then
		echo "  !! SSH 没回来" | tee -a "$LOG"; bad=$((bad+1)); continue
	fi
	res=$(ssh -o ConnectTimeout=10 "$HOST" \
		'echo 0 > /sys/class/backlight/l11a/brightness 2>/dev/null
		 sh /root/camsv_up.sh >/tmp/boot_up.log 2>&1
		 v4l2-ctl -d /dev/video0 --stream-mmap --stream-count=20 --stream-to=/dev/null >/dev/null 2>&1
		 echo "bat=$(cat /sys/class/power_supply/bq28z610-0/capacity) stopped=$(grep -c """streaming stopped""" /tmp/boot_up.log 2>/dev/null || echo 0)"' 2>/dev/null)
	echo "  $res" | tee -a "$LOG"
	# 用字节数判 PASS：camsv_up.sh 自己会抓 20 帧并在日志里报数
	b=$(ssh -o ConnectTimeout=10 "$HOST" 'grep -oE "[0-9]+ bytes" /tmp/boot_up.log | head -1' 2>/dev/null)
	if echo "$b" | grep -q "480000000"; then
		echo "  PASS (480000000 bytes)" | tee -a "$LOG"; ok=$((ok+1))
	else
		echo "  FAIL ($b)" | tee -a "$LOG"; bad=$((bad+1))
	fi
done
echo | tee -a "$LOG"
echo "=== 汇总: PASS $ok / FAIL $bad   日志 $LOG" | tee -a "$LOG"
