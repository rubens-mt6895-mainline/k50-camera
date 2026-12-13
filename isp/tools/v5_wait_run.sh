#!/usr/bin/env bash
# wait for the device to come back, then run the given device command file
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
for i in $(seq 1 40); do
  if ssh $SSHOPTS "$DEV" 'true' 2>/dev/null; then echo "device up after $i tries"; break; fi
  sleep 4
done
bash /mnt/d/K50-Debian/tools/v5_enroll_probe.sh
