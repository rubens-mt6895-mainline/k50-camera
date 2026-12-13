#!/bin/bash
# Deploy ta_host.v89 and try an empty-store enroll with the load_finger stubs on.
# No finger press required: TA_PRESS reads stdin; we feed blank lines so the
# flow runs straight through to PRE_ENROLL and prints its status.
set -u
DEV=${DEV:-root@10.140.181.68}
KEY=${KEY:-/home/luis/.ssh/k50_key}
SSH="ssh -i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=6 $DEV"
SCP="scp -i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=6"

for i in $(seq 1 20); do $SSH true 2>/dev/null && break; sleep 5; done

$SCP /mnt/d/K50-Debian/out/ta_host.v89 "$DEV:/opt/goodixta/bin/ta_host.v89" >/dev/null || exit 1
$SSH "chmod +x /opt/goodixta/bin/ta_host.v89"
echo "--- deployed v89: $($SSH 'md5sum /opt/goodixta/bin/ta_host.v89') ---"

$SSH 'cd /opt/goodixta && printf "\n\n\n\n" | env GOODIXTA_QUIET=0 TA_SEED_CFG=1 TA_NOOP_LOADFINGER=1 TA_PRESS=1 TA_MIN_TPL=24 timeout 60 ./bin/ta_host.v89 ./ta/goodixfp.ta enroll 1 > /tmp/en89.log 2>&1; echo rc=$?'
echo "=== interesting lines ==="
$SSH 'grep -aE "loader|PRE_ENROLL|press finger|status=|errno|finger so|max_finger|switch_finger|auth_token" /tmp/en89.log | tail -40'
