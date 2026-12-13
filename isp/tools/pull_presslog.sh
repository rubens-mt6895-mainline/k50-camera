#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
scp -O $SSHOPTS "$DEV:/tmp/press1.log" /mnt/d/K50-Debian/out/press1.log >/dev/null 2>&1
wc -l /mnt/d/K50-Debian/out/press1.log
