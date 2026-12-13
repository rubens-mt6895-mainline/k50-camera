#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'sed -n "525,580p" /tmp/v5en.log; echo ===; grep -c "GF_TA\]\[E\]" /tmp/v5en.log; echo ===; ls -l /var/lib/goodixta'
