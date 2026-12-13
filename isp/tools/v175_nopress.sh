#!/bin/bash
# Device-side: v175 dispatch readout WITHOUT a finger (PGW_AUTO=1) and with
# TA_LOG_LEVEL=5, to see which branch the TA hands the 0x80 frame to.
set -u
HOST=/opt/goodixta/bin/ta_host.v175
TA=/opt/goodixta/ta/goodixfp.ta
LOG=/tmp/v175.log

pkill -f "fp_enroll_client[.]py" 2>/dev/null
pkill -f "ta_host .*enroll" 2>/dev/null
systemctl stop goodix-fprintd 2>/dev/null
sleep 2
: > "$LOG"

env GOODIXTA_QUIET=1 TA_PGWATCH=1 PGW_AUTO=1 TA_DAC_FROM_OTP=1 TA_MIN_TPL=10 TA_LOG_LEVEL=5 \
	"$HOST" "$TA" enroll 1 > "$LOG" 2>&1
rc=$?

echo "rc=$rc"
echo "--- v175 dispatch readout ---"
grep -aE "v175 dispatch|v175 after polls" "$LOG" | tail -8
echo "--- irq / enroll lines ---"
grep -aE "IRQ status|ENROLL status|g_fpTemplateNum|tplcheck" "$LOG" | tail -12
echo "--- branch counters (gf_irq_enroll / gf_algo_enroll / swipe) ---"
echo -n "gf_irq_enroll: "; grep -ac "gf_irq_enroll" "$LOG"
echo -n "gf_algo_enroll: "; grep -ac "gf_algo_enroll" "$LOG"
echo -n "swipe_enroll: "; grep -ac "swipe_enroll" "$LOG"
echo -n "gf_algo lines: "; grep -ac "\[gf_algo\]" "$LOG"
echo -n "total lines: "; wc -l < "$LOG"
echo "--- sample of any gf_algo / gf_irq lines ---"
grep -aE "\[gf_algo\]|\[gf_irq\]" "$LOG" | tail -12
