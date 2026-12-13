#!/bin/bash
# bootstrap_slot.sh -- 空 store 引导：造一个占位 finger_0_0.so 让 max_finger_size 能取到
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
SZ=${1:-57687}
$SSH "cd /opt/goodixta
S=/var/lib/goodixta
[ -f \$S/finger_0_0.so.orig ] && rm -f \$S/finger_0_0.so.orig
dd if=/dev/zero of=\$S/finger_0_0.so bs=1 count=$SZ status=none
chown k50:k50 \$S/finger_0_0.so; chmod 600 \$S/finger_0_0.so
ls -l \$S/finger_0_0.so
printf \"\n\n\" | TA_PRESS=1 TA_SEED_CFG=1 TA_LOG_LEVEL=0 timeout 40 ./bin/ta_host.v88 ./ta/goodixfp.ta enroll 1 > /tmp/bs_$SZ.log 2>&1
echo '=== key lines ==='
grep -aE 'PRE_ENROLL status|fingerlist|up to the limit|max_finger_size|finger so size|press finger|ENROLL status|errno=100[0-9]' /tmp/bs_$SZ.log | head -25
echo '=== store now ==='
ls -l \$S"