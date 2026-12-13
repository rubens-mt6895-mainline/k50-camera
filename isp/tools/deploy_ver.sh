#!/bin/sh
# Deploy a built probe binary to the device, retrying while sshd comes back.
# usage: sh tools/deploy_ver.sh v166
V=${1:-v166}
SRC=/mnt/d/K50-Debian/out/ta_host.$V
KEY=/home/luis/.ssh/k50_key
DEV=root@10.140.181.68

i=0
while [ $i -lt 12 ]; do
	i=$((i + 1))
	if scp -q -i "$KEY" -o BatchMode=yes -o StrictHostKeyChecking=no "$SRC" "$DEV:/opt/goodixta/bin/" 2>/dev/null; then
		break
	fi
	echo "scp attempt $i failed, retrying"
	sleep 4
done
ssh -i "$KEY" -o BatchMode=yes -o StrictHostKeyChecking=no "$DEV" \
	"chmod +x /opt/goodixta/bin/ta_host.$V; md5sum /opt/goodixta/bin/ta_host.$V; ls -l /opt/goodixta/ta/goodixfp.ta"
