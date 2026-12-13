#!/bin/bash
# Auto enrollment: every time the finger goes down (image mean < PGW_ENTER),
# the host captures and adds one template. Cues tell the user when to press.
# Usage: auto_enroll.sh [rounds]
set -u
N=${1:-12}
cd /opt/goodixta || exit 1
LOG=/tmp/auto_enroll.log
: > "$LOG"

cue() {
  [ -f "/opt/goodixta/cues/$1.wav" ] || return 0
  runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 wpctl set-mute @DEFAULT_AUDIO_SINK@ 0 >/dev/null 2>&1
  runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.40 >/dev/null 2>&1
  runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 pw-play "/opt/goodixta/cues/$1.wav" >/dev/null 2>&1
}

(
  tail -n0 -F "$LOG" 2>/dev/null | while read -r line; do
    case "$line" in
      *"=== press finger"*) cue press ;;
      *"PGWATCH: pressed"*|*"PGWATCH: ok"*|*"PGWATCH: got"*) cue lift ;;
      *"POST_ENROLL"*|*"SAVE"*|*"done:"*) cue done ;;
    esac
  done
) &
WATCH=$!
trap 'kill $WATCH 2>/dev/null' EXIT

echo "=== auto enroll start $(date +%T) rounds=$N ===" >> "$LOG"
timeout 3600 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip \
  TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=180 TA_MIN_TPL=10 \
  ./bin/ta_host.v174 ./ta/goodixfp.ta enroll "$N" >> "$LOG" 2>&1
echo "=== auto enroll end rc=$? $(date +%T) ===" >> "$LOG"
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
ls -l /var/lib/goodixta/ >> "$LOG" 2>&1
cue done
