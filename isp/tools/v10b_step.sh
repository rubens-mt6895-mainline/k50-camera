set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
cat > /tmp/v10b.sh <<'EOS'
#!/bin/bash
cd /opt/goodixta
timeout 40 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SET_SCREEN_BYTE=0x51 DAC_TRIM=1 TA_STEP_ONE=1 ./bin/ta_host.v10 ./ta/goodixfp.ta presence 1 > /tmp/v10b.log 2>&1
echo "== step/irqtype =="; grep -E "step=|get_irq_type|IRQ type" /tmp/v10b.log | head -12
echo "== mode/1107 =="; grep -E "1107|dac validity|set mode" /tmp/v10b.log | head -10
echo "== polls =="; grep -c "chip poll" /tmp/v10b.log
echo "== regs =="; grep -E "after-init-cmd|after-dac-seq" /tmp/v10b.log
chown -R k50:k50 /var/lib/goodixta
EOS
scp $SSHOPTS -O /tmp/v10b.sh "$DEV:/tmp/v10b.sh" >/dev/null 2>&1
for i in $(seq 1 20); do ssh $SSHOPTS "$DEV" 'chmod +x /tmp/v10b.sh; /tmp/v10b.sh' && break; sleep 4; done
