#!/bin/bash
L=/root/authloop.log
echo "=== finger_0_0 opens ==="
grep -a 'finger_0_0' "$L" | head -6
echo "=== store ==="
ls -l /var/lib/goodixta | sed 's/  */ /g' | grep -aE 'finger|asp|auth_token'
echo "=== press blocks ==="
grep -ac 'put the ENROLLED finger' "$L"
echo "=== frames ==="
grep -ac 'frame len=' "$L"
