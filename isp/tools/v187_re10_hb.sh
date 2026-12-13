#!/bin/bash
# Progress heartbeat for the 10-press re-enroll (device side).
L=/root/v187_re10.log
for i in $(seq 1 60); do
  p=$(grep -c 'PRESS detected' "$L" 2>/dev/null || echo 0)
  t=$(grep -o 'tplcheck prev=[0-9]* tpl=[0-9]*' "$L" 2>/dev/null | tail -1)
  echo "[$i] presses=$p $t"
  grep -q '=== done ===' "$L" && { echo FINISHED; break; }
  sleep 5
done
