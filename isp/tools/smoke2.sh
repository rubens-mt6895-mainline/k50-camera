#!/bin/bash
# smoke2.sh -- 验证重编二进制的 presence（无按压），并读他们的安装约定
set -u
KEY=/home/luis/.ssh/k50_key
SSH="ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -i $KEY root@10.140.181.68"
TA=/opt/goodixta/ta/goodixfp.ta

echo "=== rebuilt (bin/ta_host) presence 8 ==="
timeout 40 $SSH "GOODIXTA_QUIET=1 timeout 20 /opt/goodixta/bin/ta_host.build $TA presence 8 2>&1 | tail -8; echo rc=\$?"

echo
echo "=== README install section ==="
sed -n '1,200p' /mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/README.md | grep -n -A4 -i 'install\|systemd\|pam\|deploy' | head -60
echo
echo "=== common-auth-k50 (PAM) ==="
cat /mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/src/common-auth-k50
echo
echo "=== goodix-fprintd.py head ==="
head -40 /mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/src/goodix-fprintd.py
