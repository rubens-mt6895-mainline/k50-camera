#!/bin/bash
# run_enroll_gate.sh - start an enrollment on the device with the v168 press gate.
#
# usage (on host):  ssh root@dev 'bash -s' <VER> <ITERS> <WAIT> < run_enroll_gate.sh
#   VER    ta_host version suffix, e.g. v168
#   ITERS  enroll iteration cap (each iteration = one accepted press)
#   WAIT   seconds to let it run before printing the log tail
set -u

V=${1:-v168}
ITERS=${2:-1}
WAIT=${3:-45}
TA=/opt/goodixta/ta/goodixfp.ta
LOG=/tmp/en_$V.log

: > "$LOG"
env GOODIXTA_QUIET=1 TA_LOG_LEVEL=4 TA_PGWATCH=1 PGW_TIMEOUT="${PGW_TIMEOUT:-40}" TA_DAC_FROM_OTP=1 \
	TA_MIN_TPL=16 \
	setsid nohup /opt/goodixta/bin/ta_host."$V" "$TA" enroll "$ITERS" >> "$LOG" 2>&1 &
echo "== pid =="
echo $!
sleep "$WAIT"
echo "== gate lines =="
grep -aE 'PGWATCH|IRQ status|\[enroll\] (DETECT|INIT|SCREEN_ON|status|enroll)' "$LOG" | tail -30
echo "== tail =="
tail -6 "$LOG"
