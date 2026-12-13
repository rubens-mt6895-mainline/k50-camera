set -u
cd /mnt/d/K50-Debian
if [ ! -f /tmp/ta.dis ]; then aarch64-linux-gnu-objdump -d refs/luis_goodix_ta_v2/goodix-ta/bin/goodixfp.ta > /tmp/ta.dis; fi
grep -n "4ff9c\|#0x4ff" /tmp/ta.dis | head -40
