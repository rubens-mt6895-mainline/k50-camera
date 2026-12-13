#!/bin/sh
# fp_authfeed.sh [seconds] [feed_ms]
# Long unattended run of the PROVEN auth path: TA_PRESS reads Enter from stdin,
# so a paced feeder replaces the human.  This is the only path where the
# trustlet emits its own finger verdict (FDT_isTouchedByFinger) and the only one
# that has ever matched.  INT is sampled alongside.
SEC=${1:-600}
FMS=${2:-2000}
P=/sys/bus/spi/devices/spi0.0/powered
STAMP=$(date +%H%M%S)
LOG=/home/k50/fp_authfeed_$STAMP.log
INT=/home/k50/fp_int_authfeed_$STAMP.log
SUM=/home/k50/fp_authfeed_summary_$STAMP.txt
cd /opt/goodixta || exit 1

pkill -x ta_host 2>/dev/null
echo 0 > $P; sleep 2; echo 1 > $P; sleep 1

setsid nohup python3 /root/fp_int_sampler.py "$INT" $((SEC + 40)) >/dev/null 2>&1 &
XPID=$!

echo "=== authfeed start $(date +%H:%M:%S) sec=$SEC feed=${FMS}ms ==="
( while :; do sleep "$(awk "BEGIN{printf \"%.2f\", $FMS/1000}")"; echo; echo; done ) | \
	TA_PRESS=1 TA_LOG_LEVEL=${TA_LOG_LEVEL:-3} GOODIXTA_QUIET=1 \
	timeout --foreground $SEC ./bin/ta_host ta/goodixfp.ta auth 400 > "$LOG" 2>&1

kill $XPID 2>/dev/null

{
	echo "=== authfeed summary $(date +%H:%M:%S) ==="
	echo "log=$LOG int=$INT"
	echo "matches=$(grep -a -c 'MATCH!' "$LOG") getuserid=$(grep -a -c 'get user id' "$LOG") presses=$(grep -a -c 'press ' "$LOG")"
	echo "fdt_finger1=$(grep -a -c 'FDT_isTouchedByFinger=1' "$LOG") fdt_finger2=$(grep -a -c 'FDT_isTouchedByFinger=2' "$LOG") fdt_image=$(grep -a -c 'GF_FDT_IMAGE' "$LOG")"
	echo "quality=$(grep -a -c 'image_quality=[0-9]' "$LOG") valid_area=$(grep -a -c 'valid_area=[0-9]' "$LOG")"
	echo "verdicts:"
	grep -a -o 'IRQ status=[0-9]* irq_type=0x[0-9a-f]*' "$LOG" | sort | uniq -c | head -8
	echo "auth verdict lines:"
	grep -a '\[auth\] verdict' "$LOG" | sort | uniq -c | head -6
	echo "captured / no match:"
	echo "captured=$(grep -a -c 'frame=CAPTURED' "$LOG") nomatch=$(grep -a -c 'no match on this press' "$LOG")"
	echo "int summary:"
	python3 /root/fp_int_summary.py "$INT" 2>&1 | head -20
} > "$SUM" 2>&1
cat "$SUM"
echo "###### AUTHFEED RESULT: matches=$(grep -a -c 'MATCH!' "$LOG") getuserid=$(grep -a -c 'get user id' "$LOG") fdt1=$(grep -a -c 'FDT_isTouchedByFinger=1' "$LOG") captured=$(grep -a -c 'frame=CAPTURED' "$LOG") ######"
