#!/bin/bash
L=/root/v192auth.log
echo "1006 count: $(grep -ac 'errno=1006' "$L")"
echo "1064 count: $(grep -ac 'errno=1064' "$L")"
echo "=== first 1006 context ==="
N=$(grep -an 'errno=1006' "$L" | head -1 | cut -d: -f1)
if [ -n "$N" ]; then sed -n "$((N-25)),$((N+3))p" "$L" | grep -aE 'auth\]|dbg|1006|1064|frame len|spi#'; fi
