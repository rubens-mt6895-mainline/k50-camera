#!/bin/bash
set -u
LOG=/root/v187press.log
echo "=== TA log between press and POST_ENROLL ==="
sed -n '695,830p' "$LOG" | grep -v 'cfg#\|spi#.*tx:\|cont\]' | grep 'talog' | sed -n '1,80p'
