#!/bin/bash
set -u
LOG=${1:-/tmp/auto_enroll.log}
echo "=== lines mentioning save/auth_token/status set ==="
grep -n -iE 'early SAVE|pre-SAVE|save ok|persist|auth_token|set_finger_status|finger_0_0|save finger' "$LOG" | tail -40
echo "=== context around first pre-SAVE-loop ==="
n=$(grep -n 'pre-SAVE-loop' "$LOG" | head -1 | cut -d: -f1)
[ -n "${n:-}" ] && sed -n "$((n>20?n-20:1)),$((n+40))p" "$LOG"
