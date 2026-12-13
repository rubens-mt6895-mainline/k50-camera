#!/bin/sh
# fp_fdt1076.sh [hold_seconds] [arg_spec]
#
# Hypothesis under test: GF_CMD_FDT_DOWN_TIMEOUT (id 1076, recovered from the TA's
# own command-name table) is the vendor's "wait for a real finger" arming call: the
# trustlet programs the sensor's own FDT (finger-detect) mode.  While it holds, the
# free-running ~50 Hz INT we always see should stop or change character, and a touch
# should then produce a real event.  No human press is needed to read the result --
# we only watch the INT line and the driver's finger latch.
#
# usage: fp_fdt1076.sh [hold_seconds] [arg_spec]      (HOST=/root/ta_host.v98)
HOLD=${1:-25}
ARG=${2:-0x60:30000,0x64:30000,0x68:30000,0x6c:30000}
HOST=${HOST:-/root/ta_host.v98}
L=/home/k50/fp_fdt1076.log
I=/home/k50/fp_fdt1076_int.log

pkill -x ta_host 2>/dev/null
sleep 1
echo "== baseline (5 s, no ta_host) =="
python3 /root/fp_intwatch.py $I 5

echo "== arming: 1076 hold=${HOLD}s arg=$ARG =="
python3 /root/fp_intwatch.py $I $((HOLD + 8)) &
SAM=$!
sleep 1
cd /opt/goodixta || exit 1
TA_SEND_CMD=1076 TA_SEND_ARG="$ARG" TA_SEND_ONLY=1 TA_SEND_HOLD=$HOLD \
  TA_LOG_LEVEL=4 GOODIXTA_QUIET=1 timeout --foreground 150 \
  $HOST ta/goodixfp.ta d > $L 2>&1
echo "probe done $(date +%H:%M:%S)"
wait $SAM

echo "== probe output =="
grep -a "sendcmd\|daemon up\|WARNING\|retry\|PRE_ENROLL\|SET_ACTIVE\|SCREEN_ON" $L | cut -c1-900
echo "== int trace (tail 45) =="
tail -45 $I
