#!/bin/bash
# v12 press test: edge-driven, exactly like the retail HAL.
# The trustlet gets one GF_CMD_IRQ (1016) per hardware interrupt, nothing else.
set -u
DEV=root@10.140.181.68
SSHOPTS="-i $HOME/.ssh/k50_key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
SRC=/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin/ta_host.v12

scp $SSHOPTS -O -q "$SRC" "$DEV:/opt/goodixta/bin/ta_host.v12" || exit 1

ssh $SSHOPTS $DEV 'bash -s' <<'EOF'
set -u
cd /opt/goodixta || exit 1
chmod +x bin/ta_host.v12
echo "--- put a finger on the sensor and HOLD it for ~10 s ---"
timeout 40 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SET_SCREEN_BYTE=0x51 \
  TA_IRQ_EDGE=1 TA_IRQ_EDGE_VERBOSE=1 \
  ./bin/ta_host.v12 ./ta/goodixfp.ta presence 30 > /tmp/v12.log 2>&1
echo "== edge =="; grep -E "\[edge\]" /tmp/v12.log | head -20
echo "== irqraw =="; grep -E "\[irqraw" /tmp/v11.log /tmp/v12.log 2>/dev/null | tail -20
echo "== ta irq =="; grep -E "IRQ type|get_irq_type|irq_type=|finger DOWN|FDT_UP|fdt_up" /tmp/v12.log | head -20
echo "== err =="; grep -E "1107|set mode failed|MODE_" /tmp/v12.log | head -10
echo "== kernel irq =="; grep "spi0.0" /proc/interrupts
echo "== tail =="; tail -12 /tmp/v12.log
EOF
