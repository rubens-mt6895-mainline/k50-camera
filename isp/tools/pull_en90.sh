#!/bin/bash
# Pull /tmp/en90.log and summarise the reinit + enroll status lines.
set -u
DEV=root@10.140.181.68
KEY=/home/luis/.ssh/k50_key
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"

for i in $(seq 1 12); do
	if scp -i "$KEY" $OPTS "$DEV:/tmp/en90.log" /mnt/d/K50-Debian/out/en90.log 2>/tmp/p.err; then break; fi
	sleep 4
done
wc -l /mnt/d/K50-Debian/out/en90.log
echo "=== reinit + gate lines ==="
grep -aE 'reinit\]|== press|press finger|SET_ACTIVE|PRE_ENROLL|SCREEN|EARLY|tplcheck|errno=' /mnt/d/K50-Debian/out/en90.log | grep -avE 'lift finger' | head -40
