#!/bin/bash
# check_dummy.sh -- 检查 cmdbuf_dummy/cbsize_dummy 定义、bringup_chain/arm_authenticate 签名、各调用点作用域
set -u
F=/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/src/ta_host.c
echo "=== dummy refs ==="
grep -n 'cmdbuf_dummy\|cbsize_dummy' "$F"
echo "=== bringup_chain def ==="
grep -n 'bringup_chain' "$F" | head
echo "=== arm_authenticate def ==="
grep -n 'arm_authenticate' "$F" | head
echo "=== cmd function boundaries (subcommand dispatch) ==="
grep -n 'strcmp(argv\[2\]' "$F" | head -20
echo "=== cmdbuf declarations before each call site ==="
for ln in 2447 2721 2872 3385 3430; do
  start=$((ln-400)); [ $start -lt 1 ] && start=1
  echo "--- nearest 'uint8_t cmdbuf' above $ln ---"
  awk -v a=$start -v b=$ln 'NR>=a && NR<=b && /cmdbuf\[/ {print NR": "$0; exit}' "$F"
done
