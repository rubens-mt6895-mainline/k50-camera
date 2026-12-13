#!/bin/bash
# try_old_store.sh -- 用旧设备备份的标定 store 引导用户这套 pristine TA
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
SCP="scp -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY"
BK='/mnt/f/LuisData/DeepSeek Harness/WorkSpace/outcomputer/K50-backup-20261031-002530/k50_backup_20261031-002501.tar.gz'
rm -rf /tmp/oldstore && mkdir -p /tmp/oldstore
tar xzf "$BK" -C /tmp/oldstore --strip-components=1 k50_backup_20261031-002501/var/lib/goodixta
ls -l /tmp/oldstore/var/lib/goodixta
$SCP -r /tmp/oldstore/var/lib/goodixta root@10.140.181.68:/tmp/oldstore_
$SSH 'S=/var/lib/goodixta
rm -f $S/finger_*.so
cp -a /tmp/oldstore_/goodixta/. $S/
chown -R k50:k50 $S; chmod 700 $S; chmod 600 $S/*
ls -l $S
cd /opt/goodixta
printf "\n\n" | TA_PRESS=1 TA_SEED_CFG=1 TA_LOG_LEVEL=0 timeout 45 ./bin/ta_host.v88 ./ta/goodixfp.ta enroll 1 > /tmp/oldstore_enroll.log 2>&1
echo "=== key ==="
grep -aE "algo cfg|TA_SEED_CFG|INIT_FINISHED|PRE_ENROLL|max_finger_size|errno=10|press finger|ENROLL status" /tmp/oldstore_enroll.log | head -25
echo "=== store after ==="
ls -l $S'