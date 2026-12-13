#!/usr/bin/env bash
# Push the v3 host + trustlet + bring-up script to the device, then run it.
# Uses the legacy scp protocol: the sftp-based default hangs on this device.
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
OPTS="-O -i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
SRC=/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin

timeout 300 scp $OPTS "$SRC/ta_host.v3" "$DEV:/opt/goodixta/bin/" || exit 1
timeout 600 scp $OPTS "$SRC/goodixfp.ta" "$DEV:/opt/goodixta/ta/" || exit 1
timeout 60 scp $OPTS /mnt/d/K50-Debian/tools/v3_bringup.sh "$DEV:/opt/goodixta/" || exit 1

ssh $SSHOPTS "$DEV" 'md5sum /opt/goodixta/bin/ta_host.v3 /opt/goodixta/ta/goodixfp.ta; chmod 755 /opt/goodixta/bin/ta_host.v3'
ssh $SSHOPTS "$DEV" 'sh /opt/goodixta/v3_bringup.sh 3'
