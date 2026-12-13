#!/bin/bash
L=/root/v192auth.log
echo "get-user-id lines: $(grep -ac 'get user id' "$L")"
grep -aE 'get user id|MATCH|verdict' "$L" | tail -10
echo "=== VERDICT blocks ==="
grep -aA12 'VERDICT' "$L" | tail -40
