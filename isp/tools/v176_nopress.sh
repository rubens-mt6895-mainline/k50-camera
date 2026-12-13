#!/bin/bash
# device-side: run v176 enroll 1 with vendor order, no finger (PGW_AUTO)
cd /opt/goodixta
LOG=/tmp/v176.log
: > $LOG
env GOODIXTA_QUIET=1 TA_PGWATCH=1 PGW_AUTO=1 PGW_ENTER=136 PGW_TIMEOUT=8 \
    TA_SEVEN_FIRST=1 TA_DAC_FROM_OTP=1 TA_MIN_TPL=10 TA_LOG_LEVEL=5 \
    ./bin/ta_host.v176 ./ta/goodixfp.ta enroll 1 >> $LOG 2>&1
echo "rc=$?"
echo "--- lines: $(grep -c '' $LOG)"
echo "--- v175b lines:"
grep -n "v175b\|v175 " $LOG
echo "--- key lines:"
grep -n "PRE_ENROLL\|SET_ACTIVE_GROUP\|ENROLL status\|g_fpTemplateNum\|tplcheck\|POST_ENROLL\|SAVE final" $LOG
echo "--- counts:"
for p in gf_irq_enroll gf_algo_enroll do_swipe_enroll swipe_enroll "\[gf_irq\]" "\[gf_algo\]" "\[gf_fingerlist\]"; do
	printf '%-18s %s\n' "$p" "$(grep -c "$p" $LOG)"
done
