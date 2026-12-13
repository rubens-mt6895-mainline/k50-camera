#!/bin/bash
# try_old_store2.sh -- 正确路径地拷入旧标定 store 再试
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
SCP="scp -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY"
cd /tmp/oldstore/var/lib/goodixta
$SSH 'rm -rf /tmp/os2 && mkdir -p /tmp/os2'
$SCP gf_*.so hmac.key root@10.140.181.68:/tmp/os2/
$SSH 'S=/var/lib/goodixta
rm -f $S/finger_*
cp -a /tmp/os2/. $S/
chown -R k50:k50 $S; chmod 700 $S; chmod 600 $S/*
ls -l $S
cd /opt/goodixta
printf "\n\n" | TA_PRESS=1 TA_SEED_CFG=1 TA_LOG_LEVEL=0 timeout 45 ./bin/ta_host.v88 ./ta/goodixfp.ta enroll 1 > /tmp/os2_enroll.log 2>&1
echo "=== key ==="
grep -aE "algo cfg|INIT_FINISHED|PRE_ENROLL|max_finger_size|press finger|ENROLL status|errno=10[0-9][0-9]" /tmp/os2_enroll.log | head -25
echo "=== store after ==="
ls -l $S'