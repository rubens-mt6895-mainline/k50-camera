#!/bin/bash
# read_enroll_log.sh -- 读设备上刚才那次 enroll 的详细日志，找 1005 上下文
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
$SSH 'ls -l /var/log/goodix-fprintd-enroll.log /var/log/goodix-fprintd.log 2>&1 | head
echo "=== 1005 / REACH / max_fingers / algo cfg ==="
grep -anE "1005|REACH_FINGERS|max_fingers|algo cfg|MIN_TPL|enrolling_min|finger list|SAVE|DETECT|INIT " /var/log/goodix-fprintd-enroll.log 2>/dev/null | head -40
echo "=== first 40 lines ==="
head -40 /var/log/goodix-fprintd-enroll.log 2>/dev/null
echo "=== store now ==="
ls -la /var/lib/goodixta/ 2>&1 | head -20'