#!/bin/bash
# v11: send GF_CMD_IRQ (1016) the way the retail HAL does --
# 0x4ffa8-byte buffer, control block at +0x4fd4c, step=1 at +0x4ff9c.
#
# Bounded idle session, no finger required: what the trustlet answers to an
# un-pressed poll is what we need to know before asking anybody to touch it.
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
SRC=/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin/ta_host.v11

for i in 1 2 3; do
  scp $SSHOPTS -O "$SRC" "$DEV:/opt/goodixta/bin/ta_host.v11" >/tmp/scp11.err 2>&1 && break
  echo "scp retry $i: $(tail -1 /tmp/scp11.err)"; sleep 2
done

ssh $SSHOPTS $DEV 'bash -s' <<'EOF'
set -u
cd /opt/goodixta || exit 1
chmod +x bin/ta_host.v11
echo "kernel: $(uname -r)"
timeout 25 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SET_SCREEN_BYTE=0x51 \
  ./bin/ta_host.v11 ./ta/goodixfp.ta presence 1 > /tmp/v11.log 2>&1
echo "== lines: $(wc -l < /tmp/v11.log)"
echo "== bringup =="; grep -E "\[reinit\]|INIT_FINISHED|SCREEN_ON|PRE_ENROLL" /tmp/v11.log | head -12
echo "== dac check =="; grep -E "reg_data_dac|cal_dac_0|default_dac|dac value is error|force check" /tmp/v11.log | head -20
echo "== irqraw =="; grep -E "\[irqraw" /tmp/v11.log | head -8
echo "== irq type =="; grep -E "IRQ type|get_irq_type|irq_type=" /tmp/v11.log | head -10
echo "== step =="; grep -E "step=" /tmp/v11.log | head -10
echo "== mode/err =="; grep -E "set mode|1107|MODE_" /tmp/v11.log | head -12
echo "== tail =="; tail -8 /tmp/v11.log
EOF
