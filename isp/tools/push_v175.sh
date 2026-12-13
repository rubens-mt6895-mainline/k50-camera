#!/bin/bash
# WSL-side: push ta_host.v175 + the device script, then run it there.
# Each ssh/scp is retried: the device drops connections for a few seconds at a time.
set -u
D=root@10.140.181.68
K=$HOME/.ssh/k50_key
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
DEV=/tmp/v175_nopress.sh
LOC=/mnt/d/K50-Debian

push() {
	local src=$1 dst=$2 i
	for i in $(seq 1 20); do
		if scp -i "$K" $OPTS "$src" "$D:$dst" 2>/tmp/scp.err; then
			echo "scp ok: $dst"
			return 0
		fi
		sleep 4
	done
	echo "scp FAILED: $dst"; tail -3 /tmp/scp.err; return 1
}

run() {
	local cmd=$1 i
	for i in $(seq 1 20); do
		if ssh -i "$K" $OPTS "$D" "$cmd" 2>/tmp/ssh.err; then
			return 0
		fi
		sleep 4
	done
	echo "ssh FAILED"; tail -3 /tmp/ssh.err; return 1
}

push "$LOC/out/ta_host.v175" /opt/goodixta/bin/ta_host.v175 || exit 1
run "chmod 755 /opt/goodixta/bin/ta_host.v175 && md5sum /opt/goodixta/bin/ta_host.v175" || exit 1
push "$LOC/tools/v175_nopress.sh" "$DEV" || exit 1
run "chmod 755 $DEV && bash $DEV" || exit 1
