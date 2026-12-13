#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
for i in $(seq 1 10); do ssh $SSHOPTS "$DEV" true 2>/dev/null && break; sleep 3; done
ssh $SSHOPTS "$DEV" 'bash /opt/goodixta/press1.sh'
