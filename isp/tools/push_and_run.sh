#!/bin/bash
# push_and_run.sh <ver> <local-script> [args...] -- 等 ssh -> scp 二进制 -> scp 脚本 -> 远端执行脚本
set -u
V=${1:?need ver}; shift
SCRIPT=${1:?need script}; shift || true
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key

i=0
until ssh -o BatchMode=yes -o ConnectTimeout=6 -i "$KEY" "$DEV" true 2>/dev/null; do
	i=$((i + 1))
	[ "$i" -ge 30 ] && { echo "device down" >&2; exit 3; }
	sleep 6
done
scp -o BatchMode=yes -i "$KEY" "out/ta_host.$V" "$DEV:/opt/goodixta/bin/" >/dev/null
ssh -o BatchMode=yes -i "$KEY" "$DEV" "chmod 755 /opt/goodixta/bin/ta_host.$V; md5sum /opt/goodixta/bin/ta_host.$V"
ssh -o BatchMode=yes -i "$KEY" "$DEV" "cat > /tmp/remote_step.sh" < "$SCRIPT"
ssh -o BatchMode=yes -i "$KEY" "$DEV" "V=$V bash /tmp/remote_step.sh $*"
