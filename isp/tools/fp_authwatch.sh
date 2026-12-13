#!/bin/sh
# fp_authwatch.sh [attempts] [seconds]
# Runs the WORKING auth path (FP_VERIFY, no keyboard) in a long unattended loop
# while sampling the INT line.  The auth path is the only one where the trustlet
# emits its own finger verdict (FDT_isTouchedByFinger / GF_FDT_IMAGE) and where a
# real press has ever matched.
N=${1:-400}
SEC=${2:-400}
P=/sys/bus/spi/devices/spi0.0/powered
STAMP=$(date +%H%M%S)
INT=/home/k50/fp_int_authwatch_$STAMP.log
LOG=/home/k50/fp_authwatch_$STAMP.log
SUM=/home/k50/fp_authwatch_summary_$STAMP.txt
cd /opt/goodixta || exit 1

pkill -x ta_host 2>/dev/null
echo 0 > $P; sleep 2; echo 1 > $P; sleep 1

setsid nohup python3 /root/fp_int_sampler.py "$INT" $((SEC + 40)) >/dev/null 2>&1 &
XPID=$!

echo "=== authwatch start $(date +%H:%M:%S) attempts=$N sec=$SEC ==="
FP_VERIFY=1 TA_LOG_LEVEL=${TA_LOG_LEVEL:-3} GOODIXTA_QUIET=1 \
timeout --foreground $SEC ./bin/ta_host ta/goodixfp.ta auth $N > "$LOG" 2>&1

kill $XPID 2>/dev/null

{
	echo "=== authwatch summary $(date +%H:%M:%S) ==="
	echo "log=$LOG int=$INT"
	echo "matches=$(grep -a -c 'MATCH!' "$LOG") getuserid=$(grep -a -c 'get user id' "$LOG")"
	echo "fdt_finger1=$(grep -a -c 'FDT_isTouchedByFinger=1' "$LOG") fdt_finger2=$(grep -a -c 'FDT_isTouchedByFinger=2' "$LOG") fdt_image=$(grep -a -c 'GF_FDT_IMAGE' "$LOG")"
	echo "quality=$(grep -a -c 'image_quality=[0-9]' "$LOG") valid_area=$(grep -a -c 'valid_area=[0-9]' "$LOG") preproc_lines=$(grep -a -c 'preprocess_success_count' "$LOG")"
	echo "verdicts:"
	grep -a -o 'status=[0-9]* irq_type=0x[0-9a-f]*' "$LOG" | sort | uniq -c | head -6
	echo "auth verdict lines:"
	grep -a '\[auth\] verdict' "$LOG" | sort | uniq -c | head -6
	echo "finger-up / not-leave:"
	grep -a -o 'finger is up\|finger is not leave\|FDT down\|FDT UP' "$LOG" | sort | uniq -c
	echo "int summary:"
	python3 /root/fp_int_summary.py "$INT" 2>&1 | head -20
} > "$SUM" 2>&1
cat "$SUM"
echo "###### AUTHWATCH RESULT: matches=$(grep -a -c 'MATCH!' "$LOG") getuserid=$(grep -a -c 'get user id' "$LOG") fdt1=$(grep -a -c 'FDT_isTouchedByFinger=1' "$LOG") fdtimage=$(grep -a -c 'GF_FDT_IMAGE' "$LOG") ######"
