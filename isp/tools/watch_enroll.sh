#!/bin/bash
# Poll the device enroll log; print a compact snapshot whenever it changes.
# Usage: watch_enroll.sh [seconds]
set -u
SECS=${1:-90}
DEV=root@10.140.181.68
SSH="ssh -i $HOME/.ssh/k50_key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=6 -o BatchMode=yes"
end=$(( $(date +%s) + SECS ))
last=""
while [ "$(date +%s)" -lt "$end" ]; do
  out=$($SSH $DEV 'grep -aE "press finger|PRESS detected|PGWATCH: timeout|ENROLL status|template|SAVE status|tpl" /tmp/auto_enroll.log | tail -5' 2>/dev/null)
  if [ -n "$out" ] && [ "$out" != "$last" ]; then
    printf '%s\n--- %s\n' "$out" "$(date +%T)"
    last="$out"
  fi
  sleep 5
done
