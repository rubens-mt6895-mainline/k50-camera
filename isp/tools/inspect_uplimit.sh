#!/bin/bash
# inspect_uplimit.sh -- 查「finger store is full / 1005 REACH_FINGERS_UPLIMIT」在他们代码/文档里的处理
set -u
R=/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta
echo "=== README/docs mentions ==="
grep -rn 'REACH_FINGERS_UPLIMIT\|max_fingers\|store is full\|1005' $R/README.md $R/docs/*.md | head -30
echo
echo "=== ta_host.c loader algo cfg ==="
grep -n 'max_fingers\|algo cfg\|MIN_TPL\|enrolling_min_templates' $R/src/ta_host.c | head -30
echo
echo "=== fprintd.py enroll worker 640-760 ==="
sed -n '640,760p' $R/src/goodix-fprintd.py
