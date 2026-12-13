#!/bin/bash
# device-side: v176 vendor-order, real finger press (one press)
cd /opt/goodixta
LOG=/tmp/v176p.log
: > $LOG
VOLCMD="env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus"
CUE() { su k50 -c "$VOLCMD pw-play /opt/goodixta/cues/$1.wav" >/dev/null 2>&1; }

# cue watcher: beep when the host starts waiting for the finger
( tail -n0 -F $LOG 2>/dev/null | while read -r l; do
	case "$l" in
	*"waiting for finger"*) (su k50 -c "$VOLCMD pw-play /opt/goodixta/cues/press.wav" >/dev/null 2>&1) ;;
	*"PRESS detected"*) (su k50 -c "$VOLCMD pw-play /opt/goodixta/cues/lift.wav" >/dev/null 2>&1) ;;
	*"template saved"*) (su k50 -c "$VOLCMD pw-play /opt/goodixta/cues/done.wav" >/dev/null 2>&1) ;;
	esac
done ) &
WATCH=$!

env GOODIXTA_QUIET=1 TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=45 \
    TA_SEVEN_FIRST=1 TA_DAC_FROM_OTP=1 TA_MIN_TPL=10 TA_LOG_LEVEL=5 \
    ./bin/ta_host.v176 ./ta/goodixfp.ta enroll 1 >> $LOG 2>&1
RC=$?
kill $WATCH 2>/dev/null
echo "rc=$RC"
echo "--- vue:"
grep -n "PGWATCH\|v175b\|irq_type=\|acquired_info\|gf_irq_enroll\|gf_algo_enroll\|g_fpTemplateNum\|tplcheck\|early SAVE\|SAVE final\|template saved" $LOG | head -40
