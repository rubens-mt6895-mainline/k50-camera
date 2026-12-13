#!/usr/bin/env bash
# Push ta_host.v4 and run a 2 s presence pass with the trustlet globals dumped.
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
OPTS="-O -i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
SRC=/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin

timeout 300 scp $OPTS "$SRC/ta_host.v4" "$DEV:/opt/goodixta/bin/" || exit 1
ssh $SSHOPTS "$DEV" 'chmod 755 /opt/goodixta/bin/ta_host.v4; md5sum /opt/goodixta/bin/ta_host.v4'
ssh $SSHOPTS "$DEV" 'cd /opt/goodixta && env TA_DUMP_DETECT=1 TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip ./bin/ta_host.v4 ./ta/goodixfp.ta presence 2 > /tmp/v4dbg.log 2>&1; echo rc=$?; grep -E "^\[dbg\]|^\[reinit\]|gf_algo_common_init|max_fingers|switch_fingerprint" /tmp/v4dbg.log | head -40'
