#!/bin/bash
# v14: read 0x0126 every 100 ms and clear it via W1C 0x0124.  No 1016 is sent.
set -u
DEV=root@10.140.181.68
SSHOPTS="-i $HOME/.ssh/k50_key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
SRC=/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin/ta_host.v14
SECS=${1:-30}

scp $SSHOPTS -O -q "$SRC" "$DEV:/opt/goodixta/bin/ta_host.v14" || exit 1

ssh $SSHOPTS $DEV "bash -s -- $SECS" <<'EOF'
set -u
SECS=$1
cd /opt/goodixta || exit 1
chmod +x bin/ta_host.v14
before=$(awk '$0 ~ /spi0\.0/ {print $2}' /proc/interrupts | head -1)
timeout $((SECS+15)) env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SET_SCREEN_BYTE=0x51 \
  TA_REG_CLEAR=1 \
  ./bin/ta_host.v14 ./ta/goodixfp.ta presence $SECS > /tmp/v14.log 2>&1
after=$(awk '$0 ~ /spi0\.0/ {print $2}' /proc/interrupts | head -1)
echo "== regclear =="
grep -E "\[regclear\]" /tmp/v14.log | head -60
echo "== distinct =="
grep -oE "seen=0x[0-9a-f]+" /tmp/v14.log | sort | uniq -c | sort -rn | head
echo "== err =="
grep -E "1107|set mode failed" /tmp/v14.log | head -5 || true
echo "== irq =="
echo "spi0.0: $before -> $after"
echo "== tail =="
tail -4 /tmp/v14.log
EOF
