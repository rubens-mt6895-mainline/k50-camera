#!/bin/bash
set -u
L=/root/auth_diag.log
echo "=== algo/match lines ==="
grep -nE 'recog|Recog|match|Match|reject|quality|feature' "$L" | head -40
echo
echo "=== around first 1006 (lines 700-790) ==="
sed -n '700,790p' "$L" | grep -vE '^\s*$' | head -50
