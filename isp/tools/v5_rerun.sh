#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'cd /opt/goodixta && timeout 20 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip ./bin/ta_host.v5 ./ta/goodixfp.ta presence 1 > /tmp/v5b.log 2>&1; grep -nE "\[reinit\]|base_load_calibration|INIT_FINISHED|gf_algo_common_init\] max" /tmp/v5b.log | head -15; echo ===; grep -c "GF_TA\]\[E\]" /tmp/v5b.log'
