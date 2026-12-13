#!/bin/bash
# Deploy ta_host v92 (empty-store defaults baked in) and probe the D-Bus path.
set -u
DEV=root@10.140.181.68
KEY=/home/luis/.ssh/k50_key
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
SRC=/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/bin/ta_host

for i in $(seq 1 15); do
	if scp -i "$KEY" $OPTS "$SRC" "$DEV:/opt/goodixta/bin/ta_host.v92" 2>/tmp/scp.err; then break; fi
	echo "scp try $i: $(tail -1 /tmp/scp.err)"; sleep 4
done

ssh -i "$KEY" $OPTS "$DEV" "set -e
cp /opt/goodixta/bin/ta_host.v92 /opt/goodixta/bin/ta_host.new
chmod +x /opt/goodixta/bin/ta_host.new
mv /opt/goodixta/bin/ta_host.new /opt/goodixta/bin/ta_host
md5sum /opt/goodixta/bin/ta_host
systemctl restart goodix-fprintd
sleep 2
systemctl is-active goodix-fprintd" || exit 1

echo "=== D-Bus probe (8s, no finger) ==="
ssh -i "$KEY" $OPTS "$DEV" "python3 /usr/local/bin/fp_enroll_client.py probe 8 2>&1 | tail -12"
echo "=== enroll worker log tail ==="
ssh -i "$KEY" $OPTS "$DEV" "tail -25 /var/log/goodix-fprintd-enroll.log 2>/dev/null || echo 'no enroll log'"
