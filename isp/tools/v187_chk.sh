#!/bin/bash
set -u
LOG=/root/v187dry.log
echo "=== frame sizes ==="
grep -o 'frame len=[0-9]*' "$LOG" | sort | uniq -c | sort -rn | head
echo "=== around v187 line ==="
sed -n '690,702p' "$LOG"
echo "=== quality lines ==="
grep -n 'image_quality\|valid_image_quality' "$LOG" | head
