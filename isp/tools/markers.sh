#!/bin/bash
# markers.sh -- 对比 .bld/ta_host（用户预编译）与 bin/ta_host（修好源码重编）里的版本标记
set -u
R=/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta
for b in "$R/.bld/ta_host" "$R/bin/ta_host"; do
  echo "--- $(basename "$(dirname "$b")")/$(basename "$b") ---"
  strings -a "$b" | grep -aE '^v[0-9]{2,3}[ :]|\(v[0-9]{2,3}\)|presence_wait_lift|no template|MATCH|enroll' | head -12
done
echo "--- build-id / .comment ---"
for b in "$R/.bld/ta_host" "$R/bin/ta_host"; do
  echo "$b"; readelf -n "$b" 2>/dev/null | grep -a 'Build ID' || true
done
