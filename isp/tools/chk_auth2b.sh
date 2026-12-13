#!/bin/bash
L=/root/v188_auth2.log
echo "=== fingerlist ==="
grep -aE 'add the finger|finger_id=|finger list@|load_finger' "$L" 2>/dev/null | head -8
echo "=== tail ==="
tail -3 "$L" 2>/dev/null
