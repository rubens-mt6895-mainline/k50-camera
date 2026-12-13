#!/bin/bash
# watch_ts_open.sh -- 看 TA 在 PRE_ENROLL 阶段打开了哪些 store 对象
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
$SSH 'cd /opt/goodixta
ls -la /var/lib/goodixta
printf "\n\n" | GOODIXTA_QUIET=1 TA_PRESS=1 TA_SEED_CFG=1 TA_VERBOSE=1 TA_LOG_LEVEL=0 timeout 40 ./bin/ta_host.v88 ./ta/goodixfp.ta enroll 1 > /tmp/tswatch.log 2>&1
echo "=== [ts] open/size/unlink lines ==="
grep -a "\[ts\]" /tmp/tswatch.log | sed -n "1,60p"'