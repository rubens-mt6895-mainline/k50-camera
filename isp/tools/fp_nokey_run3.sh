#!/bin/bash
# No-Enter attempt #3.  Findings that led here:
#  - the store grew two objects that did not exist in the 23:21 state that
#    matched: gf_calibration.so (20608 B, root:root 0600, 23:57) and
#    gf_fdt_base.so (28 B, 00:00).
#  - every other store object is k50:k50, so a root-only 0600 calibration is
#    unreadable to a k50-side session -- and the TA log shows exactly the
#    matching failure: gf_cali_common_load check sensor id failed ->
#    GF_ERROR_SENSOR_HAS_CHANGED (1085) -> dac value is error -> 1107.
#  - the proven-host daemon run DID run the algorithm (gf_irq_authenticate x82)
#    but with 85 dac errors, so its frames were never trustworthy.
# Plan: snapshot the store, drop the two caches, unify ownership, then run the
# paced v91 daemon at TA_LOG_LEVEL=4 so the real image_quality/valid_area
# numbers are visible while the finger rests on the sensor.
LOG=/home/k50/fp_nokey_run3.log
BK=/root/fp_store_snapshot_0010
STORE=/var/lib/goodixta
: > "$LOG"; chmod 644 "$LOG"

mkdir -p "$BK" || exit 1
cp -a "$STORE"/. "$BK"/ || exit 1
echo "=== $(date +%T) store snapshot -> $BK ($(ls "$BK" | wc -l) entries) ===" >> "$LOG"

mv -f "$STORE/gf_calibration.so" "$BK/gf_calibration.so.removed" 2>>"$LOG"
mv -f "$STORE/gf_fdt_base.so" "$BK/gf_fdt_base.so.removed" 2>>"$LOG"
chown -R k50:k50 "$STORE"
echo "--- store after cleanup ---" >> "$LOG"
ls -la --time-style=+%m-%d_%H:%M "$STORE" | grep -v -e '^total' -e 'finger_0_' >> "$LOG"

echo "=== $(date +%T) 传感器断电复位 ===" >> "$LOG"
echo 0 > /sys/bus/spi/devices/spi0.0/powered
sleep 2
echo 1 > /sys/bus/spi/devices/spi0.0/powered
sleep 1
rm -f /tmp/goodix-fp.state

cd /opt/goodixta || exit 1
echo "=== $(date +%T) v91 守护启动：2.5s 一轮，TA_LOG_LEVEL=4 ===" >> "$LOG"
echo ">>> 把手指按在传感器上【别动】，保持 40 秒（力度像平时解锁）" >> "$LOG"

timeout 140 env TA_VERBOSE_FRAMES=1 GOODIXTA_QUIET=1 TA_LOG_LEVEL=4 \
	TA_ROUND_MS=2500 TA_ARM_SETTLE_MS=1500 TA_STATE_FILE=/tmp/goodix-fp.state \
	/root/ta_host.v91 ta/goodixfp.ta d >> "$LOG" 2>&1

echo "=== $(date +%T) 守护退出 ===" >> "$LOG"
{
	echo "--- 结果 ---"
	echo "get user id 次数: $(sed -n '1,/守护退出/p' "$LOG" | grep -ac 'get user id')"
	echo "state 文件: $(cat /tmp/goodix-fp.state 2>/dev/null || echo '(无)')"
	echo "dac value is error: $(sed -n '1,/守护退出/p' "$LOG" | grep -ac 'dac value is error')"
	echo "SENSOR_HAS_CHANGED: $(sed -n '1,/守护退出/p' "$LOG" | grep -ac 'SENSOR_HAS_CHANGED')"
	echo "gf_irq_authenticate: $(sed -n '1,/守护退出/p' "$LOG" | grep -ac 'gf_irq_authenticate')"
	echo "--- 图像质量行 ---"
	grep -a -e 'image_quality' -e 'valid_area' -e 'preprocess_success_count' "$LOG" | head -12
	echo "--- 存储里新生成的对象 ---"
	ls -la --time-style=+%m-%d_%H:%M "$STORE" | grep -v -e '^total' -e 'finger_0_' | tail -12
} >> "$LOG" 2>&1
