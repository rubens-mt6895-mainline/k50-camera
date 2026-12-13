#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'cd /opt/goodixta && timeout 40 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip ./bin/ta_host ./ta/goodixfp.ta presence 2 > /tmp/v5c.log 2>&1; grep -nE "\[reinit\]|max_fingers=" /tmp/v5c.log | head -12; echo ===; ls -l /var/lib/goodixta; chown -R k50:k50 /var/lib/goodixta'
