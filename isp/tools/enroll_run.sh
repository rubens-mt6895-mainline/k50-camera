#!/usr/bin/env bash
# Cued multi-round enrollment. Usage: enroll_run.sh [rounds]
set -u
N=${1:-12}
cd /opt/goodixta || exit 1
LOG=/tmp/enroll_cued.log
: > "$LOG"

cue() {
  [ -f "/opt/goodixta/cues/$1.wav" ] || return 0
  runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 wpctl set-mute @DEFAULT_AUDIO_SINK@ 0 >/dev/null 2>&1
  runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.40 >/dev/null 2>&1
  runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 pw-play "/opt/goodixta/cues/$1.wav" >/dev/null 2>&1
}

# log watcher: drives the beeps in sync with what the host is waiting for
(
  tail -n0 -F "$LOG" 2>/dev/null | while read -r line; do
    case "$line" in
      *"=== press finger"*) cue press ;;
      *"PRESS detected"*|*"finger up"*|*"UP["*) cue lift ;;
      *"template saved"*|*"SAVE final"*|*"enroll success"*) cue done ;;
    esac
  done
) &
WATCH=$!
trap 'kill $WATCH 2>/dev/null' EXIT

timeout 900 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_MIN_TPL=10 \
  ./bin/ta_host ./ta/goodixfp.ta enroll "$N" > "$LOG" 2>&1
echo "rc=$?"
grep -nE "\[enroll\]|irq_type=0x0000000[24]|template|SAVE|GF_ERROR" "$LOG" | tail -40
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
