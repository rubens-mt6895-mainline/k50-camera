#!/bin/bash
# No-Enter attempt #2: v91 daemon (has TA_ROUND_MS pacing + a DAC-validity
# retry loop), sensor rail power-cycled first.  Pacing matters: the proven
# host cycles the seeded down/up IRQs as fast as it can, which drifts the
# sensor DAC (85x "dac value is error" + 326x NEED_RESET + repeated
# "DAC drift -- heavy recovery" in fp_nokey_run.log) and every capture then
# fails before a comparison.  With the finger resting on the sensor for the
# whole run, each round is a "finger already down" capture -- the same
# situation the interactive run had when it matched 2/8.
LOG=/home/k50/fp_nokey_run2.log
: > "$LOG"; chmod 644 "$LOG"

echo "=== $(date +%T) 传感器断电复位（rail off 2s）===" >> "$LOG"
echo 0 > /sys/bus/spi/devices/spi0.0/powered
sleep 2
echo 1 > /sys/bus/spi/devices/spi0.0/powered
sleep 1
rm -f /tmp/goodix-fp.state

cd /opt/goodixta || exit 1
echo "=== $(date +%T) v91 守护启动：2.5s 一轮，不需要按回车 ===" >> "$LOG"
echo ">>> 把手指按在传感器上【别动】，保持 30-40 秒（力度像平时解锁）" >> "$LOG"

timeout 120 env TA_VERBOSE_FRAMES=1 GOODIXTA_QUIET=1 \
	TA_ROUND_MS=2500 TA_ARM_SETTLE_MS=1500 TA_STATE_FILE=/tmp/goodix-fp.state \
	/root/ta_host.v91 ta/goodixfp.ta d >> "$LOG" 2>&1

echo "=== $(date +%T) 守护退出 ===" >> "$LOG"
{
	echo "--- 结果 ---"
	echo "get user id 次数: $(grep -ac 'get user id' "$LOG")"
	echo "state 文件: $(cat /tmp/goodix-fp.state 2>/dev/null || echo '(无)')"
	echo "dac value is error: $(grep -ac 'dac value is error' "$LOG")"
	echo "valid_area 行: $(grep -ac 'valid_area' "$LOG")"
	echo "--- 最后 10 行 ---"
	tail -10 "$LOG"
} >> "$LOG" 2>&1
