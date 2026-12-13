#!/bin/bash
L=/root/authlive.log
echo "=== verdict ==="
grep -aE 'get user id|authenticate success|no finger match|authenticate.*errno=|NOT_MATCH' "$L" | tail -10
echo "=== dbg ==="
grep -a '\[dbg\]' "$L" | tail -6
echo "=== counts ==="
echo "irq02=$(grep -ac 'irq_type=0x00000002' "$L") frame=$(grep -ac 'frame len=' "$L") succ=$(grep -ac 'get user id' "$L") nm=$(grep -ac 'no finger match' "$L")"
echo "=== tail ==="
tail -5 "$L"
