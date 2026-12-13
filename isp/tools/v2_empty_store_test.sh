#!/bin/bash
# Empty-store experiment: keep hmac.key, move the rest aside, then let the stock
# (v2) host run its bring-up and see whether the TA regenerates the objects
# (gf_data_process_info.so / auth_token.so / finger_*.so) and whether the
# 1003 cascade disappears.
set -u
S=/var/lib/goodixta
B=/root/fpstore.bak.$(date +%s)
mkdir -p "$B"
cp -a "$S"/. "$B"/ 2>/dev/null
echo "=== backup -> $B ==="
ls -l "$B"

cd /opt/goodixta || exit 1
systemctl stop goodix-fprintd 2>/dev/null
find "$S" -maxdepth 1 -type f ! -name 'hmac.key' -print -exec mv {} /root/fp_removed/ \; 2>/dev/null
mkdir -p /root/fp_removed
for f in "$S"/*; do
    [ -e "$f" ] || continue
    case "$(basename "$f")" in hmac.key|fp_removed) continue;; esac
    mv "$f" /root/fp_removed/ 2>/dev/null
done
chown k50:k50 "$S"; chmod 700 "$S"
echo "=== store now ==="; ls -l "$S"

LOG=/tmp/v2empty.log
: > "$LOG"
env GOODIXTA_PRESENCE=chip TA_LOG_LEVEL=5 ./bin/ta_host.v2 ./ta/goodixfp.ta presence 2 >> "$LOG" 2>&1
echo "=== rc=$? ==="
grep -E 'reinit|errno=10|finger so size|auth_token|data_process_info|switch_fingerprint' "$LOG" | tail -25
echo "=== store after ==="; ls -l "$S"
