#!/bin/bash
# Summarise an fdtwatch log: which sample vectors appeared, and how often.
# Usage: ssh root@dev 'bash -s' < fdtwatch_analyze.sh
LOG=${1:-/tmp/fw2.log}
echo "== running? =="
pgrep -f fdtwatch >/dev/null && echo RUNNING || echo DONE
echo "== lines =="
wc -l < "$LOG"
echo "== distinct vectors (count, samples..., mean) =="
grep -a 'fdtwatch' "$LOG" \
  | sed 's/.*fdtwatch *[0-9]* *//' \
  | sort | uniq -c | sort -rn | head -25
echo "== first/last round index =="
grep -a 'fdtwatch' "$LOG" | head -1
grep -a 'fdtwatch' "$LOG" | tail -1
