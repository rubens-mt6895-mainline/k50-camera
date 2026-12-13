#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'findmnt -no SOURCE,FSTYPE,OPTIONS / ; echo ---; ls -d /data /data/upper 2>&1; echo ---; ls /data | head; echo ---; df -h / /data 2>/dev/null; echo ---; ls /opt; echo ---; ls /root'
