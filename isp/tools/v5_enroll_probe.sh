#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'cd /opt/goodixta && timeout 30 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip ./bin/ta_host.v5 ./ta/goodixfp.ta enroll 1 > /tmp/v5en.log 2>&1; echo rc=$?; grep -nE "\[enroll\]|\[reinit\] PRE|PRE_ENROLL|SCREEN_ON|press|PRES" /tmp/v5en.log | head -40; chown -R k50:k50 /var/lib/goodixta 2>/dev/null'
