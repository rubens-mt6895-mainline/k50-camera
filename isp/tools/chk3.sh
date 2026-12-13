#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'ls /data/upper | head -20; echo ---; ls /data/upper/opt 2>&1 | head; echo ---; ls -R /data/persist 2>&1 | head -30; echo ---; tail -30 /data/k50-image-init.log'
