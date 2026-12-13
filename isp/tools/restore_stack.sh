#!/usr/bin/env bash
# Restore the goodix stack onto the device (it lives on the volatile overlay).
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
SCP="scp -O $SSHOPTS"
SRC=/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta

for i in $(seq 1 15); do
  ssh $SSHOPTS "$DEV" true 2>/dev/null && break
  sleep 3
done
ssh $SSHOPTS "$DEV" 'mkdir -p /opt/goodixta/bin /opt/goodixta/ta /opt/goodixta/cues /data/goodixta'
$SCP "$SRC/bin/ta_host.v5" "$DEV:/opt/goodixta/bin/ta_host" || exit 1
$SCP "$SRC/bin/goodixfp.ta" "$DEV:/opt/goodixta/ta/goodixfp.ta" || exit 1
$SCP /mnt/d/K50-Debian/tools/make_cues.py "$DEV:/opt/goodixta/make_cues.py" || exit 1
ssh $SSHOPTS "$DEV" 'chmod +x /opt/goodixta/bin/ta_host; python3 /opt/goodixta/make_cues.py >/dev/null; chmod -R a+rX /opt/goodixta/cues; md5sum /opt/goodixta/bin/ta_host /opt/goodixta/ta/goodixfp.ta; cp -a /opt/goodixta/. /data/goodixta/; echo restored'
