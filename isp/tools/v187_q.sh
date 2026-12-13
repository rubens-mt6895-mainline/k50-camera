#!/bin/bash
set -u
LOG=/root/v187press.log
echo "=== any quality/algo lines ==="
grep -in 'quality\|acquired\|stitch\|enroll.*algo\|not enough\|image is' "$LOG" | grep -v 'cfg#\|cont\]' | sed -n '1,40p'
echo "=== talog count ==="
grep -c 'talog' "$LOG"
echo "=== talog sample (unique) ==="
grep 'talog' "$LOG" | sed 's/^.*talog://' | sort | uniq -c | sort -rn | head -25
