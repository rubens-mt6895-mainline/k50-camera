#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'ls -la /data/upper; echo ---; ls -la /data/upper/var/lib 2>&1 | head; echo ---; ls /data/upper/home 2>&1; echo ---; ls -la /var/lib/k50/ro/opt 2>&1 | head; echo ---; ls /images 2>&1; echo ---; stat -c "%y %n" /data/upper /data/upper/usr /data/upper/etc 2>&1'
