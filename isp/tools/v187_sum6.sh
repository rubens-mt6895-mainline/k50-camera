#!/bin/bash
set -u
L=/root/v187_6.log
echo "=== press/tpl ==="
grep -E 'press finger|PRESS detected|PGWATCH: timeout|ENROLL status|tplcheck|SAVE final|finger list@' "$L" | sed 's/^\[enroll\] //' | tail -40
echo "=== quality ==="
grep -in 'quality' "$L" | grep -v 'cfg#\|cont\]' | head
echo "=== 1107 ==="
grep -c '1107' "$L"
echo "=== frame sizes ==="
grep -o 'frame len=[0-9]*' "$L" | sort | uniq -c | sort -rn | head -5
