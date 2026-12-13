#!/bin/bash
# Controlled interactive auth 8.  The Enter key is injected by /root/fp_autoenter.py
# (writing to konsole's pty master), so Luis only has to place / lift his finger.
#
# Why this run: run4 showed the non-interactive path captures frames on its own
# schedule (19 captures, 6 real comparisons, 0 matches) -- its frames are not
# correlated with the finger at all.  The interactive path is the only recipe
# that ever matched (2/8 at 23:21), so first re-establish that baseline; if it
# still matches, the store is healthy and the remaining problem is purely
# "trigger the capture without an Enter".
LOG=/home/k50/fp_auth_manual.log
: > "$LOG"; chmod 644 "$LOG"
cd /opt/goodixta || { echo "no /opt/goodixta"; exit 1; }

echo "########## 交互式 auth 8（回车由脚本自动注入） ##########"
echo "看到 'put the ENROLLED finger on the sensor' -> 手指放上去，停约 2 秒（回车自动）"
echo "看到 'lift the finger FULLY'              -> 完全抬起手指（回车自动）"
echo "共 8 次；结束后会打印结果"
echo

TA_PRESS=1 GOODIXTA_QUIET=1 TA_LOG_LEVEL=3 timeout --foreground 420 \
	/opt/goodixta/bin/ta_host ta/goodixfp.ta auth 8 >> "$LOG" 2>&1

echo
echo "###### MANUAL AUTH RESULT: MATCH=$(grep -ac 'MATCH!' "$LOG") userid=$(grep -ac 'get user id' "$LOG") CAPTURED=$(grep -ac 'CAPTURED' "$LOG") NOTMATCH=$(grep -ac 'GF_ERROR_NOT_MATCH' "$LOG") ######"
grep -a -e 'MATCH!' -e 'get user id' "$LOG" | head -8
