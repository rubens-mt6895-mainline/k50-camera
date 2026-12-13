#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'D=/sys/bus/spi/devices/spi0.0; echo "finger=[$(cat $D/finger 2>&1)] powered=[$(cat $D/powered 2>&1)] reset=[$(cat $D/reset_level 2>&1)]"; dmesg | grep -iE "goodix_fp|gf_irq|irq.*goodix" | tail -15'
