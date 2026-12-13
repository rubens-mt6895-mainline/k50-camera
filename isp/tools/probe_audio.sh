#!/bin/bash
# Probe audio playback on the device (can we beep to cue the user?).
set -u
DEV=root@10.140.181.68
KEY=/home/luis/.ssh/k50_key
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"

ssh -i "$KEY" $OPTS "$DEV" 'for c in aplay paplay speaker-test ffplay mpv play speaker-test pw-play; do if command -v "$c" >/dev/null 2>&1; then echo "have $c"; fi; done
echo "--- cards ---"
cat /proc/asound/cards 2>/dev/null
echo "--- pcm ---"
cat /proc/asound/pcm 2>/dev/null
echo "--- mixer simple ---"
amixer -c 0 scontrols 2>/dev/null | head -5 || echo "amixer missing"
echo "--- users ---"
loginctl list-sessions --no-legend 2>/dev/null | head -3
ls /run/user/1000/pulse 2>/dev/null && echo pulse-socket-present
ls /run/user/1000/pipewire-0 2>/dev/null && echo pipewire-socket-present'
