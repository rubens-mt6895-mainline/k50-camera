#!/bin/bash
L=/root/v192auth.log
echo "=== status distribution ==="
grep -aoE 'IRQ status=[0-9]+' "$L" | sort | uniq -c | sort -rn | head
echo "=== frame counts ==="
grep -ac 'frame len=' "$L"
grep -aoE 'frame len=[0-9]+' "$L" | sort | uniq -c | sort -rn | head -5
echo "=== sample around a 0x02 after frame ==="
grep -an 'frame len=16325' "$L" | tail -2
