#!/bin/bash
# device-side: v177 = vendor order + area threshold 40 + 700ms pacing; N presses
cd /opt/goodixta
N=${1:-1}
LOG=/tmp/v177p.log
: > $LOG
VC="env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus"
beep() { su k50 -c "$VC pw-play /opt/goodixta/cues/$1.wav" >/dev/null 2>&1; }

( tail -n0 -F $LOG 2>/dev/null | while read -r l; do
	case "$l" in
	*"waiting for finger"*) beep press ;;
	*"PRESS detected"*) beep lift ;;
	*"template saved"*) beep done ;;
	esac
done ) &
WATCH=$!

env GOODIXTA_QUIET=1 TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=60 \
    TA_SEVEN_FIRST=1 TA_DAC_FROM_OTP=1 TA_MIN_TPL=10 TA_LOG_LEVEL=5 TA_POLL_MS=700 \
    ./bin/ta_host.v177 ./ta/goodixfp.ta enroll $N >> $LOG 2>&1
RC=$?
kill $WATCH 2>/dev/null
echo "rc=$RC"
echo "--- summary:"
grep -n "area_threshold\|quality_threshold\|PGWATCH\|IRQ status\|acquired_info\|gf_irq_enroll\] exit\|g_fpTemplateNum\|tplcheck\|early SAVE\|SAVE final\|template saved\|v175b pre-loop ENROLL" $LOG | head -50
