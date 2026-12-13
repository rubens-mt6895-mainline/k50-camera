#!/bin/bash
# Stop any running enrollment client + park the TA host.
set -u
DEV=root@10.140.181.68
KEY=/home/luis/.ssh/k50_key
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"

ssh -i "$KEY" $OPTS "$DEV" 'pkill -f fp_enroll_client.py 2>/dev/null
pkill -f "ta_host.*enroll" 2>/dev/null
sleep 1
echo "--- killed ---"
pgrep -af "fp_enroll_client|ta_host" || echo "none running"
echo "=== audio ==="
for c in aplay paplay speaker-test ffplay mpv sox play spd-say; do command -v $c >/dev/null && echo "have $c"; done
ls /dev/snd 2>/dev/null || echo "no /dev/snd"
echo "=== leds / vibra ==="
ls /sys/class/leds 2>/dev/null; ls /sys/class/timed_output 2>/dev/null || echo "no timed_output"
echo "=== screen ==="
ls /sys/class/backlight 2>/dev/null; ls /sys/class/graphics 2>/dev/null | head -3'
