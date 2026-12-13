#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'grep -i goodix /proc/interrupts; echo ---; ls /sys/bus/spi/devices/; echo ---; for d in /sys/bus/spi/devices/*; do echo "$d -> $(cat $d/modalias 2>/dev/null)"; done; echo ---; ls /sys/bus/spi/devices/spi3.0/ 2>/dev/null; echo ---; grep -i -A3 goodix /proc/device-tree/spi*/goodix* 2>/dev/null | head'
