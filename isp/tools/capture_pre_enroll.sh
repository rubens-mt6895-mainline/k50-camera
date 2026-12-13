#!/bin/bash
# capture_pre_enroll.sh -- 抓 PRE_ENROLL 1003 前后的完整上下文
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
$SSH 'cd /opt/goodixta
printf "\n\n" | GOODIXTA_QUIET=1 TA_PRESS=1 TA_SEED_CFG=1 TA_LOG_LEVEL=3 timeout 40 ./bin/ta_host.v88 ./ta/goodixfp.ta enroll 1 > /tmp/seed_enroll.log 2>&1
echo "=== PRE_ENROLL context (60 lines before) ==="
n=$(grep -an "PRE_ENROLL status" /tmp/seed_enroll.log | head -1 | cut -d: -f1)
echo "line=$n"
[ -n "$n" ] && sed -n "$((n>60?n-60:1)),$((n+3))p" /tmp/seed_enroll.log
echo "=== error lines only ==="
grep -anE "\[E\]|errno=" /tmp/seed_enroll.log | tail -30'