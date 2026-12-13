#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'grep -nE "spi0.0|mtk-eint|goodix" /proc/interrupts | head -20; echo ---; cat /sys/bus/spi/devices/spi0.0/uevent; echo ---; grep -c . /proc/interrupts'
