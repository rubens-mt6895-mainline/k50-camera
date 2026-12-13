#!/bin/bash
# Run TA_ASPFIX for each stored finger, then show whether sidecars appeared.
cd /opt/goodixta || exit 1
for pair in "0 2576980377" "0 -1145324613" "0 -572662307"; do
  set -- $pair
  gid=$1; fid=$2
  echo "=== aspfix gid=$gid fid=$fid ==="
  TA_ASPFIX="$fid" TA_ASPFIX_GID="$gid" TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip \
    timeout 30 ./bin/ta_host.v190 ./ta/goodixfp.ta auth 1 2>&1 | \
    grep -aE 'aspfix|ready save so|asp_template_features|save_persistent|exit\. err' | head -12
done
echo "=== store after ==="
ls -l /var/lib/goodixta/ | grep -a asp_template || echo "no asp_template_* files"
