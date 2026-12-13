#!/usr/bin/env bash
# WSL-side: push the v3 host + bring-up script and run it over ssh.
# Device must be booted into Debian.  Override with DEV=root@<ip>.
set -u
DEV=${DEV:-root@10.140.181.68}
KEY=${KEY:-$HOME/.ssh/k50_key}
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
BIN=/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin/ta_host.v3
SCRIPT=/mnt/d/K50-Debian/tools/v3_bringup.sh

push() {
	local src=$1 dst=$2 i
	for i in $(seq 1 20); do
		scp -i "$KEY" $OPTS "$src" "$DEV:$dst" 2>/tmp/scp.err && return 0
		sleep 4
	done
	echo "scp $dst failed:"; tail -2 /tmp/scp.err; return 1
}

push "$BIN" /opt/goodixta/bin/ta_host.v3 || exit 1
push "$SCRIPT" /opt/goodixta/v3_bringup.sh || exit 1

for i in $(seq 1 20); do
	ssh -i "$KEY" $OPTS "$DEV" 'sh /opt/goodixta/v3_bringup.sh 3' 2>/tmp/ssh.err && exit 0
	sleep 4
done
echo "ssh failed:"; tail -2 /tmp/ssh.err 2>/dev/null
exit 1
