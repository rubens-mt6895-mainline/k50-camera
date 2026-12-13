#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'ls -l /sys/bus/spi/devices/spi0.0/; echo --- driver:; ls -l /sys/bus/spi/devices/spi0.0/driver; echo --- dmesg:; dmesg | grep -i -E "goodix|gf-spi|gf_spi" | tail -20'
