#!/bin/bash
L=/root/v192auth.log
echo "=== around best= ==="
grep -an 'best=41' "$L" | tail -3
N=$(grep -an 'best=41' "$L" | tail -1 | cut -d: -f1)
if [ -n "$N" ]; then sed -n "$((N-12)),$((N+25))p" "$L"; fi
