#!/bin/bash
# No-Enter test.  After a real rail power-cycle the sensor's DAC/calibration
# state is healthy again (dac errors 0, SENSOR_HAS_CHANGED 0) and the TA's IRQ
# loop returns a normal NOT_MATCH per idle frame.  So the resident daemon --
# no Enter, no TA_PRESS -- should be able to match a real press on its own and
# stamp /tmp/goodix-fp.state, which is exactly what goodix-fp-pam polls.
LOG=/home/k50/fp_nokey_run.log
: > "$LOG"; chmod 644 "$LOG"

echo "=== $(date +%T) 先给传感器断电复位（rail off 2s）===" >> "$LOG"
echo 0 > /sys/bus/spi/devices/spi0.0/powered
sleep 2
echo 1 > /sys/bus/spi/devices/spi0.0/powered
sleep 1
echo "powered=$(cat /sys/bus/spi/devices/spi0.0/powered)" >> "$LOG"
rm -f /tmp/goodix-fp.state

cd /opt/goodixta || exit 1
echo "=== $(date +%T) 守护已启动（无需回车）===" >> "$LOG"
echo ">>> 把录入的那根手指按在屏幕上：停稳约 1 秒 -> 抬起 -> 间隔 3 秒，重复 4-5 次" >> "$LOG"

timeout 180 env TA_VERBOSE_FRAMES=1 GOODIXTA_QUIET=1 \
	./bin/ta_host ta/goodixfp.ta d >> "$LOG" 2>&1

echo "=== $(date +%T) 守护退出 ===" >> "$LOG"
{
	echo "--- 结果 ---"
	echo "get user id 次数: $(grep -ac 'get user id' "$LOG")"
	echo "state 文件: $(cat /tmp/goodix-fp.state 2>/dev/null || echo '(无)')"
	echo "--- 最后几行 ---"
	tail -14 "$LOG"
} >> "$LOG" 2>&1
