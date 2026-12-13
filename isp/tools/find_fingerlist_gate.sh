#!/bin/bash
# find_fingerlist_gate.sh -- 在 re/src 里找 gf_fingerlist_is_enroll_allowed 的判据
set -u
cd /mnt/d/K50-Debian
grep -rln 'is_enroll_allowed' re/src/ 2>/dev/null | head
echo "=== ==="
for f in $(grep -rln 'is_enroll_allowed' re/src/ 2>/dev/null | head -3); do
  echo "--- $f ---"
  sed -n '1,120p' "$f"
done
