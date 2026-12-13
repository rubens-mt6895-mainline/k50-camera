#!/bin/bash
L=/root/authloop.log
echo "=== attempts ==="
grep -ac 'PRESS NOW' "$L"
echo "=== results ==="
grep -aE 'authenticate success|get user id|no finger match|verdict:|errno=1006|errno=1064|NOT_MATCH|attempt .* exit=' "$L" | tail -24
echo "=== dbg ==="
grep -a '\[dbg\] pre=' "$L" | tail -4
echo "=== irq ==="
grep -aoE 'irq_type=0x0000000[0-9a-f]' "$L" | sort | uniq -c | sort -rn | head -5
