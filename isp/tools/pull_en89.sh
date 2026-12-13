#!/bin/bash
# Pull /tmp/en89.log and show what precedes each 1003 (INIT_FINISHED / PRE_ENROLL / SCREEN_ON).
set -u
DEV=${DEV:-root@10.140.181.68}
KEY=${KEY:-/home/luis/.ssh/k50_key}
SSH="ssh -i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=6"
SCP="scp -i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=6"

for i in $(seq 1 20); do $SSH true 2>/dev/null && break; sleep 5; done
$SCP "$DEV:/tmp/en89.log" /mnt/d/K50-Debian/out/en89.log >/dev/null 2>&1
echo "=== size: $(stat -c%s /mnt/d/K50-Debian/out/en89.log) ==="
for pat in "INIT_FINISHED status=1003" "PRE_ENROLL status=1003" "SCREEN_ON status=1003"; do
  echo "----- context for: $pat"
  grep -n "$pat" /mnt/d/K50-Debian/out/en89.log | head -3
done
echo "=== last TA error lines mentioning a non-1003 errno (sub-function failures) ==="
grep -aE "errno=[0-9]+" /mnt/d/K50-Debian/out/en89.log | grep -v "invoke_cmd_entry_point" | tail -30
