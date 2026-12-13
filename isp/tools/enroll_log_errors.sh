#!/bin/bash
# enroll_log_errors.sh -- 看那次 enroll 日志里的错误/校准相关行
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
$SSH 'echo "=== errors/otp/calib ==="
grep -anE "\[E\]|errno=|calibration|otp|OTP|base_|1034|1035|1063|1058|PRE_ENROLL|pre_enroll|enroll_allowed|used_count|max_count" /var/log/goodix-fprintd-enroll.log | head -60
echo "=== lines 280-340 ==="
sed -n "280,340p" /var/log/goodix-fprintd-enroll.log'