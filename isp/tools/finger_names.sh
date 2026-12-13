#!/bin/bash
# finger_names.sh -- 看他们接受的手指名列表
set -u
R=/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/src/goodix-fprintd.py
grep -n 'FINGER\|InvalidFingername\|index-finger\|_FINGERS' $R | head -20
echo "=== context ==="
grep -n -B3 -A12 'InvalidFingername' $R | head -40
