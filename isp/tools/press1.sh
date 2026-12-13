#!/usr/bin/env bash
# One-press enroll probe with an audible cue. Run on the device as root.
set -u
cd /opt/goodixta || exit 1
export XDG_RUNTIME_DIR=/run/user/1000

cue() {
  [ -f "/opt/goodixta/cues/$1.wav" ] || return 0
  runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 wpctl set-mute @DEFAULT_AUDIO_SINK@ 0 >/dev/null 2>&1
  runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.40 >/dev/null 2>&1
  runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 pw-play "/opt/goodixta/cues/$1.wav" >/dev/null 2>&1
}

LOG=/tmp/press1.log
cue press
timeout 45 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_MIN_TPL=10 \
  ./bin/ta_host ./ta/goodixfp.ta enroll 1 > "$LOG" 2>&1
rc=$?
echo "rc=$rc"
grep -nE "\[reinit\]|\[enroll\]|\[presence\]|irq_type|acquired_info|template|GF_TA\]\[E\]\[gf_irq|ENROLL" "$LOG" | sed -n '1,80p'
echo "=== summary"
grep -c "irq_type=0x00000002" "$LOG" | sed 's/^/fing_down_events=/'
grep -c "irq_type=0x00000004" "$LOG" | sed 's/^/fing_up_events=/'
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
