set -e
cd /mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta
if [ ! -f /tmp/ta.dis ]; then aarch64-linux-gnu-objdump -d bin/goodixfp.ta > /tmp/ta.dis; fi
echo "=== lines mentioning 4ff9c ==="
grep -n "4ff9c" /tmp/ta.dis | head -40
echo "=== context around first hit ==="
n=$(grep -n "4ff9c" /tmp/ta.dis | head -1 | cut -d: -f1)
if [ -n "$n" ]; then sed -n "$((n-14)),$((n+8))p" /tmp/ta.dis; fi
