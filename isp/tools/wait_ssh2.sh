#!/usr/bin/env bash
# Retry ssh until the Debian side answers (sshd may still be starting).
set -u
DEV=${DEV:-root@10.140.181.68}
KEY=${KEY:-$HOME/.ssh/k50_key}
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
N=${1:-12}
for i in $(seq 1 "$N"); do
	if out=$(ssh -i "$KEY" $OPTS "$DEV" 'uname -r; uptime; id -un' 2>&1); then
		printf 'OK after %d tries\n%s\n' "$i" "$out"
		exit 0
	fi
	printf 'try %d: %s\n' "$i" "$(printf '%s' "$out" | tail -1)"
	sleep 20
done
exit 1
