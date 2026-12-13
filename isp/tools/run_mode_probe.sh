#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
for i in $(seq 1 5); do
  scp -O $SSHOPTS /mnt/d/K50-Debian/tools/v5_mode_probe.sh "$DEV:/opt/goodixta/mode_probe.sh" >/dev/null 2>&1 && break
  sleep 3
done
ssh $SSHOPTS "$DEV" 'bash /opt/goodixta/mode_probe.sh 2>&1 | tail -40'
