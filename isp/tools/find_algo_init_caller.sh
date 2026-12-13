#!/bin/bash
# find_algo_init_caller.sh -- 找 gf_algo_init 的调用链（谁传的 config blob）
set -u
cd /mnt/d/K50-Debian
grep -rln 'gf_algo_init\b' re/src/ | head
echo "=== header/caller info ==="
for f in $(grep -rln 'callers:.*gf_algo_init\b' re/src/ | head -5); do
  echo "--- $f"
  grep -m1 'callers' "$f"
done
