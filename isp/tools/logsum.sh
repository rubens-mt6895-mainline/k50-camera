#!/bin/bash
# Device-side: summarize one enrollment run.
set -u
LOG=${1:-/tmp/auto_enroll.log}
echo "=== counts ==="
printf 'PRESS      : %s\n' "$(grep -c 'PRESS detected' "$LOG")"
printf 'ENROLL ok  : %s\n' "$(grep -c 'ENROLL status=0' "$LOG")"
printf 'ENROLL bad : %s\n' "$(grep -c 'ENROLL status=[1-9]' "$LOG")"
printf '1107 lines : %s\n' "$(grep -c 1107 "$LOG")"
echo "=== tplcheck (last 6) ==="
grep 'tplcheck' "$LOG" | tail -6
echo "=== finger list / node ==="
grep -E 'finger list@|finger node dump' "$LOG" | tail -4
echo "=== SAVE block ==="
grep -E 'SAVE|pre-SAVE|early SAVE|slot|find_slot' "$LOG" | tail -30
echo "=== store ==="
ls -l /var/lib/goodixta/ | grep -E 'finger|auth_token' || echo '(no finger objects)'
