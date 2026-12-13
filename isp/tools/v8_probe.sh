set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
for i in $(seq 1 20); do
  scp $SSHOPTS -O /mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin/ta_host.v8 "$DEV:/opt/goodixta/bin/ta_host.v8" >/tmp/scp8.err 2>&1 && break
  sleep 4
done
cat > /tmp/v8run.sh <<'EOS'
#!/bin/bash
cd /opt/goodixta
chmod +x bin/ta_host.v8
timeout 40 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SET_SCREEN_BYTE=0x51 TA_STEP_ONE=1 ./bin/ta_host.v8 ./ta/goodixfp.ta presence 1 > /tmp/v8.log 2>&1
echo "== step / get_irq_type =="; grep -E "step=|get_irq_type|IRQ type|chip state" /tmp/v8.log | head -20
echo "== polls =="; grep -c "chip poll" /tmp/v8.log; grep "chip poll" /tmp/v8.log | tail -3
echo "== mode =="; grep -E "set mode" /tmp/v8.log | head -5
chown -R k50:k50 /var/lib/goodixta
EOS
scp $SSHOPTS -O /tmp/v8run.sh "$DEV:/tmp/v8run.sh" >/dev/null 2>&1
for i in $(seq 1 20); do ssh $SSHOPTS "$DEV" 'chmod +x /tmp/v8run.sh; /tmp/v8run.sh' && break; sleep 4; done
