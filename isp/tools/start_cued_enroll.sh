#!/bin/bash
# Upload the device-side cued-enroll scripts and run them.
set -u
DEV=root@10.140.181.68
KEY=/home/luis/.ssh/k50_key
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"

scp -i "$KEY" $OPTS /mnt/d/K50-Debian/tools/cue_watch.sh "$DEV:/opt/goodixta/cues/cue_watch.sh" || exit 1
scp -i "$KEY" $OPTS /mnt/d/K50-Debian/tools/enroll_cued.sh "$DEV:/opt/goodixta/cues/enroll_cued.sh" || exit 1
ssh -i "$KEY" $OPTS "$DEV" "chmod +x /opt/goodixta/cues/*.sh; bash /opt/goodixta/cues/enroll_cued.sh"
