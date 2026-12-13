#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'ls -la /data/upper/var/lib/goodixta 2>&1 | head -5; echo ---; ls /usr/local/sbin /usr/local/bin 2>/dev/null | head -20; echo ---; command -v k50-image-init; ls -l /usr/local/sbin/k50-image-init /sbin/k50-image-init 2>&1; echo ---; grep -n "persist" $(command -v k50-image-init) 2>/dev/null | head -20'
