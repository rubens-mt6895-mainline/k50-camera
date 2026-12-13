#!/bin/bash
# Device-side: start cued enrollment (run as root on the K50).
set -u
CUE=/opt/goodixta/cues
LOG=/var/log/goodix-fprintd-enroll.log

su k50 -c "env XDG_RUNTIME_DIR=/run/user/1000 wpctl set-volume @DEFAULT_AUDIO_SINK@ 1.0" 2>&1 | tail -1

pkill -f "cue_watch[.]sh" 2>/dev/null
pkill -f "fp_enroll_client[.]py" 2>/dev/null
pkill -f "ta_host .*enroll" 2>/dev/null
sleep 1

systemctl restart goodix-fprintd
sleep 3
: > "$LOG"

setsid nohup "$CUE/cue_watch.sh" > /tmp/cue.log 2>&1 < /dev/null &
sleep 1
cd /tmp
setsid nohup python3 /usr/local/bin/fp_enroll_client.py enroll 600 > /tmp/enroll_run.log 2>&1 < /dev/null &
sleep 5

echo "--- cue watcher ---"
pgrep -af "cue_watch[.]sh" || echo "watcher NOT running"
echo "--- client ---"
cat /tmp/enroll_run.log
echo "--- prompts so far ---"
grep -aE "press finger|put finger|lift finger|ENROLL status|g_fpTemplateNum|template saved" "$LOG" | tail -8
