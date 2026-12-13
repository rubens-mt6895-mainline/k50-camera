#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'D=/sys/bus/spi/devices/spi0.0; for i in 1 2 3; do echo "finger=$(cat $D/finger 2>&1) powered=$(cat $D/powered 2>&1) reset=$(cat $D/reset_level 2>&1)"; sleep 1; done; echo ---; ls $D/statistics; echo ---; grep -i "goodix_fp" /proc/kallsyms | head -5; echo ---; cat /sys/module/goodix_fp/parameters/* 2>/dev/null | head'
