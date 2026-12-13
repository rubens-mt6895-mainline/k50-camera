#!/usr/bin/env bash
# Push ta_host.v5 (transfer-size fix) and run a 2 s presence pass.
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
OPTS="-O -i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
SRC=/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin

timeout 300 scp $OPTS "$SRC/ta_host.v5" "$DEV:/opt/goodixta/bin/" || exit 1
ssh $SSHOPTS "$DEV" 'chmod 755 /opt/goodixta/bin/ta_host.v5; md5sum /opt/goodixta/bin/ta_host.v5'
ssh $SSHOPTS "$DEV" 'cd /opt/goodixta && env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip ./bin/ta_host.v5 ./ta/goodixfp.ta presence 2 > /tmp/v5.log 2>&1; echo rc=$?; echo "=== reinit ==="; grep -nE "\[reinit\]|\[loader\]" /tmp/v5.log | head -20; echo "=== TA errors ==="; grep -nE "\[GF_TA\]\[E\]" /tmp/v5.log | head -20; echo "=== presence ==="; grep -nE "\[presence\]" /tmp/v5.log | head -8; chown -R k50:k50 /var/lib/goodixta 2>/dev/null'
