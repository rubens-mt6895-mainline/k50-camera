#!/bin/bash
# Device-side: one-press validation of enrollment with our Oct-30 host (v174).
# Press detection = frame mean (works), not the chip's FDT down-IRQ (broken).
set -u
HOST=/opt/goodixta/bin/ta_host.v174
TA=/opt/goodixta/ta/goodixfp.ta
LOG=/tmp/en174.log
CUE=/opt/goodixta/cues

pkill -f "fp_enroll_client[.]py" 2>/dev/null
pkill -f "ta_host .*enroll" 2>/dev/null
systemctl stop goodix-fprintd 2>/dev/null
sleep 2
: > "$LOG"

# cue watcher: two rising tones = press now, three = a template landed
(
	tail -n0 -F "$LOG" 2>/dev/null | while IFS= read -r l; do
		case "$l" in
		*"waiting for finger"*) su k50 -c "env XDG_RUNTIME_DIR=/run/user/1000 pw-play $CUE/press.wav" >/dev/null 2>&1 & ;;
		*"template saved"*|*"SAVE final status=0"*) su k50 -c "env XDG_RUNTIME_DIR=/run/user/1000 pw-play $CUE/done.wav" >/dev/null 2>&1 & ;;
		esac
	done
) &
WPID=$!

su k50 -c "env XDG_RUNTIME_DIR=/run/user/1000 wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.25" >/dev/null 2>&1

echo "STARTED: waiting for ONE press (up to 60s)"
env GOODIXTA_QUIET=1 TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=55 TA_DAC_FROM_OTP=1 TA_MIN_TPL=10 TA_LOG_LEVEL=3 \
	"$HOST" "$TA" enroll 1 > "$LOG" 2>&1
rc=$?
sleep 1
kill $WPID 2>/dev/null
pkill -f "tail -n0 -F $LOG" 2>/dev/null

echo "enroll rc=$rc"
echo "--- gate + template evidence ---"
grep -aE "PGWATCH:|ENROLL status|g_fpTemplateNum|template saved|POST_ENROLL|SAVE final|1107" "$LOG" | tail -14
echo "--- store now ---"
ls -l /var/lib/goodixta/ | tail -12
