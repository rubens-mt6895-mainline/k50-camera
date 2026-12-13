#!/bin/bash
# Sample the goodix EINT counter twice to see whether the line moves while idle.
set -u
DEV=root@10.140.181.68
SSHOPTS="-i $HOME/.ssh/k50_key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS $DEV 'bash -s' <<'EOF'
set -u
read_cnt() { awk '$0 ~ /spi0\.0/ {print $2}' /proc/interrupts | head -1; }
a=$(read_cnt)
sleep 10
b=$(read_cnt)
echo "idle10s: $a -> $b"
# also raw line for context
awk '$0 ~ /spi0\.0/' /proc/interrupts
echo "--- finger sysfs ---"
cat /sys/bus/spi/devices/spi0.0/goodix_fp/finger 2>/dev/null || echo "(no finger attr)"
EOF
