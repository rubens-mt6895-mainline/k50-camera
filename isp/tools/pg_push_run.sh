#!/bin/bash
# Upload our v174 probe + runner, then execute the 60s pressgate run.
set -u
DEV=root@10.140.181.68
KEY=/home/luis/.ssh/k50_key
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"

scp -i "$KEY" $OPTS /mnt/d/K50-Debian/out/ta_host.v174 "$DEV:/opt/goodixta/bin/ta_host.v174" || exit 1
ssh -i "$KEY" $OPTS "$DEV" "chmod +x /opt/goodixta/bin/ta_host.v174" || exit 1
scp -i "$KEY" $OPTS /mnt/d/K50-Debian/tools/pg_run.sh "$DEV:/tmp/pg_run.sh" || exit 1
ssh -i "$KEY" $OPTS "$DEV" "chmod +x /tmp/pg_run.sh; bash /tmp/pg_run.sh"
