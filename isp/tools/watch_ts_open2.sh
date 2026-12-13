#!/bin/bash
# watch_ts_open2.sh -- verbose 打开，抓 TA 对 store 的 open 名字
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
$SSH 'cd /opt/goodixta
printf "\n\n" | TA_PRESS=1 TA_SEED_CFG=1 TA_LOG_LEVEL=0 timeout 40 ./bin/ta_host.v88 ./ta/goodixfp.ta enroll 1 > /tmp/tswatch2.log 2>&1
echo "=== open lines ==="
grep -a "\[ts\] open" /tmp/tswatch2.log | sed -n "1,50p"
echo "=== size lines (count) ==="
grep -ac "\[ts\] size" /tmp/tswatch2.log
echo "=== PRE_ENROLL ==="
grep -a "PRE_ENROLL status" /tmp/tswatch2.log | head -3'