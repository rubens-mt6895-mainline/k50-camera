#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
SCP="scp -O $SSHOPTS"
for f in press1.sh enroll_run.sh; do
  $SCP "/mnt/d/K50-Debian/tools/$f" "$DEV:/opt/goodixta/$f" || exit 1
done
ssh $SSHOPTS "$DEV" 'chmod +x /opt/goodixta/press1.sh /opt/goodixta/enroll_run.sh; cp -a /opt/goodixta/press1.sh /opt/goodixta/enroll_run.sh /data/goodixta/; ls -l /opt/goodixta'
