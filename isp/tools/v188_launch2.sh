#!/bin/bash
set -u
setsid nohup bash /tmp/a9.sh >/dev/null 2>&1 &
sleep 5
pgrep -af ta_host.v188 || echo none
grep -E 'finger list@|add the finger|finger_id=' /root/v188_auth2.log 2>/dev/null | head -6
