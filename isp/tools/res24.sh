#!/bin/bash
L=/tmp/auth_v2.log
echo "=== match/score ==="
grep -aE 'authenticate success|finger_id=[0-9]|no finger match|no match on this press|env score|score=' "$L" | tail -12
echo "=== results ==="
grep -aoE 'status=[0-9]+|irq_type=0x[0-9a-f]+' "$L" | sort | uniq -c | tail -12
echo "=== dbg ==="
grep -a '\[dbg\]' "$L" | tail -4
echo "=== running ==="
pgrep -af 'ta_host.v189 .*auth' || echo STOPPED
