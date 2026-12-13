#!/bin/bash
# device-side: v177 with N presses; cue watcher fully detached so ssh can return
cd /opt/goodixta
N=${1:-12}
LOG=/tmp/v177p.log
: > $LOG
VC="env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus"
beep() { su k50 -c "$VC pw-play /opt/goodixta/cues/$1.wav" >/dev/null 2>&1; }

cat > /tmp/cue_$LOG.sh <<'EOS'
#!/bin/bash
LOG=$1
VC="env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus"
beep() { su k50 -c "$VC pw-play /opt/goodixta/cues/$1.wav" >/dev/null 2>&1; }
tail -n0 -F "$LOG" 2>/dev/null | while read -r l; do
	case "$l" in
	*"waiting for finger"*) beep press ;;
	*"PRESS detected"*) beep lift ;;
	*"template saved"*) beep done ;;
	esac
done
EOS
chmod +x /tmp/cue_$LOG.sh
setsid nohup /tmp/cue_$LOG.sh $LOG >/dev/null 2>&1 < /dev/null &
disown 2>/dev/null

env GOODIXTA_QUIET=1 TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=90 \
    TA_SEVEN_FIRST=1 TA_DAC_FROM_OTP=1 TA_MIN_TPL=10 TA_LOG_LEVEL=5 TA_POLL_MS=700 \
    ./bin/ta_host.v177 ./ta/goodixfp.ta enroll $N >> $LOG 2>&1
RC=$?
pkill -f "cue_$LOG" 2>/dev/null
pkill -f "tail -n0 -F $LOG" 2>/dev/null
echo "rc=$RC"
echo "--- tpl progression:"
grep -n "tplcheck\|template saved\|PGWATCH: PRESS\|SAVE final\|success enroll" $LOG | tail -40
