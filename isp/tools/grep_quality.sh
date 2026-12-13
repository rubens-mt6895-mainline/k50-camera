#!/bin/bash
for f in /root/en24.log /root/v191.log /root/v192auth.log /root/auth_v2.log /root/asp_on3.log /root/geo.log; do
  [ -f "$f" ] || continue
  n=$(grep -ac 'select_quality' "$f")
  echo "$f select_quality=$n imgq_lines=$(grep -ac 'image_quality' "$f")"
done
echo "=== sample image_quality lines ==="
grep -ah 'image_quality' /root/*.log 2>/dev/null | sed 's/.*\[gf_algo\]//' | sort | uniq -c | sort -rn | head -12
echo "=== select_quality sample ==="
grep -ah 'select_quality' /root/*.log 2>/dev/null | tail -5
