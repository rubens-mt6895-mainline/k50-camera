#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'uptime; ls -l /opt/goodixta 2>&1 | head; echo ---; ls -l /opt/goodixta/bin /opt/goodixta/ta 2>&1 | head; echo ---; ls /var/lib/goodixta'
