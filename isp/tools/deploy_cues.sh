#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
SCPOPTS="-O $SSHOPTS"
scp $SCPOPTS /mnt/d/K50-Debian/tools/make_cues.py "$DEV:/opt/goodixta/make_cues.py" || exit 1
ssh $SSHOPTS "$DEV" 'python3 /opt/goodixta/make_cues.py; chmod -R a+rX /opt/goodixta/cues; ls -l /opt/goodixta/cues'
