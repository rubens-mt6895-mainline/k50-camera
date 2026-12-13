#!/bin/bash
# v13: raw 0x0126 watch. No trustlet IRQ command is sent at all.
set -u
DEV=root@10.140.181.68
SSHOPTS="-i $HOME/.ssh/k50_key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
SRC=/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin/ta_host.v13
SECS=${1:-30}

scp $SSHOPTS -O -q "$SRC" "$DEV:/opt/goodixta/bin/ta_host.v13" || exit 1

ssh $SSHOPTS $DEV "bash -s -- $SECS" <<'EOF'
set -u
SECS=$1
cd /opt/goodixta || exit 1
chmod +x bin/ta_host.v13
before=$(awk '$0 ~ /spi0\.0/ {print $2}' /proc/interrupts | head -1)
echo "--- put a finger on the sensor and HOLD it for ~10 s (${SECS}s window) ---"
timeout $((SECS+15)) env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SET_SCREEN_BYTE=0x51 \
  TA_REG_WATCH=1 \
  ./bin/ta_host.v13 ./ta/goodixfp.ta presence $SECS > /tmp/v13.log 2>&1
after=$(awk '$0 ~ /spi0\.0/ {print $2}' /proc/interrupts | head -1)
echo "== regwatch =="
grep -E "\[regwatch\]" /tmp/v13.log | head -40
echo "== nonzero =="
grep -E "\[regwatch\].*r126=0x(?!0000)" -P /tmp/v13.log | head -20 || true
echo "== err =="
grep -E "1107|set mode failed|q=-" /tmp/v13.log | head -10 || true
echo "== irq count =="
echo "spi0.0: $before -> $after"
echo "== tail =="
tail -6 /tmp/v13.log
EOF
