#!/bin/bash
L=/root/v192auth.log
echo "=== match/success/score ==="
grep -aiE 'match|success|score|retry|reject' "$L" | grep -av 'IRQ status' | tail -25
echo "=== tail 15 ==="
tail -15 "$L"
