#!/bin/bash
# show_lift_calls.sh -- 打印 presence_wait_lift 的每个调用点上下文
set -u
F=/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/src/ta_host.c
for n in "$@"; do
  echo "=== lines $n .. $((n+16)) ==="
  sed -n "${n},$((n+16))p" "$F"
done
