#!/bin/bash
# Deploy ta_host.v90 with retries; each ssh/scp retried independently.
set -u
DEV=root@10.140.181.68
KEY=/home/luis/.ssh/k50_key
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
PAD=${PAD:-536}

ok=0
for i in $(seq 1 15); do
	if scp -i "$KEY" $OPTS /mnt/d/K50-Debian/out/ta_host.v90 "$DEV:/opt/goodixta/bin/ta_host.v90" 2>/tmp/scp.err; then
		ok=1; break
	fi
	echo "scp try $i failed: $(tail -1 /tmp/scp.err)"
	sleep 4
done
[ "$ok" = 1 ] || { echo "scp gave up"; exit 1; }

for i in $(seq 1 15); do
	if ssh -i "$KEY" $OPTS "$DEV" "chmod +x /opt/goodixta/bin/ta_host.v90 && md5sum /opt/goodixta/bin/ta_host.v90" 2>/tmp/ssh.err; then
		ok=2; break
	fi
	echo "ssh try $i failed: $(tail -1 /tmp/ssh.err)"
	sleep 4
done
[ "$ok" = 2 ] || { echo "ssh gave up"; exit 1; }

echo "=== running enroll with TA_PADLEN=$PAD ==="
ssh -i "$KEY" $OPTS "$DEV" "cd /opt/goodixta && printf '\n\n\n\n' | env GOODIXTA_QUIET=0 TA_SEED_CFG=1 TA_NOOP_LOADFINGER=1 TA_PADLEN=$PAD TA_PRESS=1 TA_MIN_TPL=24 timeout 60 ./bin/ta_host.v90 ./ta/goodixfp.ta enroll 1 > /tmp/en90.log 2>&1; echo rc=\$?; grep -aE 'reinit\]|enroll\]|loader\] TA_|press finger|errno' /tmp/en90.log | tail -32"
