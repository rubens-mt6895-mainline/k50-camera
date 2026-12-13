#!/bin/bash
# Deploy ta_host v91 (padding covers direct ta_invoke sites too) and re-run the
# no-press enroll.
set -u
DEV=root@10.140.181.68
KEY=/home/luis/.ssh/k50_key
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
V=v91
PAD=${PAD:-536}

for i in $(seq 1 15); do
	if scp -i "$KEY" $OPTS "/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/bin/ta_host" "$DEV:/opt/goodixta/bin/ta_host.$V" 2>/tmp/scp.err; then break; fi
	echo "scp try $i: $(tail -1 /tmp/scp.err)"; sleep 4
done

ssh -i "$KEY" $OPTS "$DEV" "chmod +x /opt/goodixta/bin/ta_host.$V; md5sum /opt/goodixta/bin/ta_host.$V" || exit 1

echo "=== enroll with TA_PADLEN=$PAD ==="
ssh -i "$KEY" $OPTS "$DEV" "cd /opt/goodixta && printf '\n\n\n\n' | env GOODIXTA_QUIET=0 TA_SEED_CFG=1 TA_NOOP_LOADFINGER=1 TA_PADLEN=$PAD TA_PRESS=1 TA_MIN_TPL=24 timeout 60 ./bin/ta_host.$V ./ta/goodixfp.ta enroll 1 > /tmp/en91.log 2>&1; echo rc=\$?"
ssh -i "$KEY" $OPTS "$DEV" "grep -aE 'reinit\]|enroll\]|loader\] TA_|SAVE|errno=|finger_0_|auth_token' /tmp/en91.log | tail -30"
