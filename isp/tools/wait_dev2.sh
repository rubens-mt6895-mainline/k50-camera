#!/usr/bin/env bash
# Wait for a *working* sshd (banner + auth), then run the v3 bring-up test.
set -u
DEV=${DEV:-root@10.140.181.68}
KEY=${KEY:-$HOME/.ssh/k50_key}
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
for i in $(seq 1 80); do
	if ssh -i "$KEY" $OPTS "$DEV" true 2>/dev/null; then
		echo "sshd ready after $((i * 15))s"
		bash /mnt/d/K50-Debian/tools/push_v3.sh
		exit $?
	fi
	sleep 15
done
echo "sshd never became usable within 20 minutes"
exit 1
