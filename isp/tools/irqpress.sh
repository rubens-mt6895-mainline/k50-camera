#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'prev=-1; end=$((SECONDS+50)); while [ $SECONDS -lt $end ]; do c=$(awk "/spi0.0/{print \$2}" /proc/interrupts); if [ "$c" != "$prev" ]; then echo "$(date +%H:%M:%S) irq=$c finger=$(cat /sys/bus/spi/devices/spi0.0/finger)"; prev=$c; fi; sleep 0.3; done; echo "final irq=$prev"'
