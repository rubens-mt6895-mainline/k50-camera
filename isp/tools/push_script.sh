#!/bin/bash
# Wait for the phone, push a ta_host build, then run any device-side tool script.
# usage: push_script.sh <version> <tools/xxx.sh> [args passed to that script...]
set -u
HOST=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
OPTS="-i $KEY -o BatchMode=yes -o StrictHostKeyChecking=no -o ConnectTimeout=6"
V=${1:-v165}
SCRIPT=${2:?need a device script}
shift 2
ONLINE=0
for i in $(seq 1 15); do
	if ssh $OPTS $HOST 'true' >/dev/null 2>&1; then
		echo "== online after $i tries =="
		ONLINE=1
		break
	fi
	echo "[try $i] offline"
	sleep 8
done
if [ "$ONLINE" != 1 ]; then
	echo "== device never came back =="
	exit 1
fi
scp -q $OPTS "/mnt/d/K50-Debian/out/ta_host.$V" "$HOST:/opt/goodixta/bin/ta_host.$V" || {
	echo "== scp failed =="
	exit 1
}
ssh $OPTS $HOST "chmod +x /opt/goodixta/bin/ta_host.$V" || exit 1
ssh $OPTS $HOST 'bash -s' "$V" "$@" < "/mnt/d/K50-Debian/$SCRIPT"
