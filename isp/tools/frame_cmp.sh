#!/bin/bash
set -u
L=/tmp/auth3.log
echo "=== 每次尝试的最终状态 ==="
grep -nE '=== ATTEMPT|=== EXIT|AUTHENTICATE\(arm\)|matched=' $L | tail -20
echo
echo "=== 认证帧尺寸 ==="
grep -oE 'frame len=[0-9]+' $L | sort | uniq -c
echo
echo "=== 录入时的帧尺寸（上一轮日志） ==="
grep -oE 'frame len=[0-9]+' /tmp/auto_enroll.log 2>/dev/null | sort | uniq -c | head
