#!/bin/bash
# Upload a device-side helper and run it (keeps quoting out of the ssh layer).
set -u
DEV=root@10.140.181.68
KEY=/home/luis/.ssh/k50_key
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=10 -o BatchMode=yes"
S=${1:?usage: run_dev.sh <local-script> [args...]}
shift || true
BASE=$(basename "$S")
scp -i "$KEY" $OPTS "/mnt/d/K50-Debian/tools/$BASE" "$DEV:/tmp/$BASE" >/dev/null || exit 1
ssh -i "$KEY" $OPTS "$DEV" "chmod +x /tmp/$BASE; /tmp/$BASE $*"
