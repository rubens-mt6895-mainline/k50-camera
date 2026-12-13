#!/bin/bash
# Poll the device a few times; print UP/DOWN per attempt.
for i in $(seq 1 6); do
  if timeout 3 bash -c 'echo > /dev/tcp/10.140.181.68/22' 2>/dev/null; then
    echo "$(date +%T) UP"
    exit 0
  fi
  echo "$(date +%T) DOWN"
  sleep 6
done
exit 1
