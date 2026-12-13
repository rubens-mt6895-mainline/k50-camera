#!/bin/bash
# inspect_luis_src.sh -- 看 python 服务/PAM helper 的依赖与调用路径
set -u
R=/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta
echo "=== fprintd.py imports ==="
grep -n '^import\|^from' $R/src/goodix-fprintd.py
echo "=== fprintd.py key paths/binaries ==="
grep -n 'ta_host\|/opt/goodixta\|/var/lib/goodixta\|STATE\|subprocess\|systemctl' $R/src/goodix-fprintd.py | head -30
echo
echo "=== pam helper imports/paths ==="
grep -n '^import\|^from' $R/src/goodix-fp-pam.py
grep -n 'ta_host\|/opt/goodixta\|STATE\|TA_PRESS\|subprocess\|/usr/local/bin' $R/src/goodix-fp-pam.py | head -30
echo
echo "=== helper scripts heads ==="
for f in $R/src/goodix-fp-status.sh $R/src/goodix-fp-syncslots.sh $R/src/goodix-fp-restore.sh; do
  echo "--- $(basename $f) ---"; head -15 "$f"
done
