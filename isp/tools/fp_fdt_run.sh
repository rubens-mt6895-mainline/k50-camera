#!/bin/bash
# fp_fdt_run.sh -- v90 "no-fake" probe, run as root on the K50.
#
# Question: with a freshly power-cycled sensor (healthy DAC) and with the host
# NOT pinning the mode global (0x982790) and NOT seeding a fake "finger down"
# event, does the trustlet park the sensor in its own low-power finger-detect
# (FDT) mode?  The 10-01 proven log does exactly that after every auth:
#     [gf_irq][irq_process] find out current mode 0
#     [gf_milan][gf_milan_switch_mode] auto_switch_mode_flag=1
#     [gf_milan][gf_milan_switch_mode] suspend_data_sampling_flag=1
# while all of our runs keep the mode global at 2, skip milan_switch_mode and
# leave the sensor free-running ~50 Hz.
#
# Usage: bash /root/fp_fdt_run.sh [secs]   (default 25)
set -u

SECS=${1:-25}
SPI=/sys/bus/spi/devices/spi0.0/powered
STAMP=$(date +%m%d-%H%M%S)
LOG=/home/k50/fp_fdt1_$STAMP.log

irq() {
	awk '/mt-eint/ && /spi0\.0/ { s=0; for (i=2; i<=NF; i++) if ($i ~ /^[0-9]+$/) s+=$i; print s; exit }' /proc/interrupts
}

echo "=== rail power-cycle (2 s off) ==="
echo 0 > "$SPI"; sleep 2; echo 1 > "$SPI"; sleep 1
echo "powered=$(cat $SPI)"
grep -E 'gpio-136|gpio-216' /sys/kernel/debug/gpio

P0=$(irq); sleep 3; P1=$(irq)
echo "baseline INT free-run: delta $((P1 - P0)) edges / 3 s"

echo "=== stop any ta_host ==="
pkill -x ta_host 2>/dev/null
sleep 1

cd /opt/goodixta || exit 1
echo "=== start v90 daemon: TA_NO_MODE_FORCE=1 TA_NO_IRQ_SEED=1 ==="
TA_NO_MODE_FORCE=1 TA_NO_IRQ_SEED=1 \
TA_ROUND_MS=2500 TA_ARM_SETTLE_MS=1500 \
TA_STATE_FILE=/tmp/goodix-fp.state \
GOODIXTA_QUIET=1 TA_VERBOSE_FRAMES=1 \
setsid nohup /root/ta_host.v90 ta/goodixfp.ta d > "$LOG" 2>&1 &
sleep 2

echo "=== INT rate per second (idle, no human) ==="
P=$P1
for i in $(seq 1 "$SECS"); do
	sleep 1
	N=$(irq)
	echo "[$(date +%H:%M:%S)] t=${i}s INT=$N (+$((N - P)) this second)"
	P=$N
done

echo "=== tail of $LOG ==="
tail -30 "$LOG"

echo "=== marker counts in $LOG ==="
for pat in "find out current mode" "milan_switch_mode" "auto_switch_mode_flag" \
	"suspend_data_sampling" "gf_fdt_init" "set FDT DOWN" "set FDT UP" \
	"fdt init failed" "get fdt base failed" "read fdt delta" \
	"dac value is error" "FINGER_NOT_LEAVE" "SENSOR_HAS_CHANGED" \
	"NEED_RESET" "irq_process" "gf_irq_authenticate" "preprocess_success_count" \
	"get user id" "GF_ERROR_NOT_MATCH" "CAPTURED"; do
	printf '%-26s %s\n' "$pat" "$(grep -a -c -- "$pat" "$LOG" 2>/dev/null)"
done

echo "=== last 12 raw TA log lines ==="
grep -a -n 'talog:' "$LOG" 2>/dev/null | tail -12

pkill -x ta_host
echo "=== done. LOG=$LOG ==="
