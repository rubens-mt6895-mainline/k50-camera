set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
cat > /tmp/v9probe.sh <<'EOS'
#!/bin/bash
cd /opt/goodixta
rm -f /tmp/v9p.log /tmp/v9q.log
( timeout 60 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SET_SCREEN_BYTE=0x51 DAC_REPROG=1 TA_STEP_ONE=1 ./bin/ta_host.v9 ./ta/goodixfp.ta presence 1 > /tmp/v9p.log 2>&1; echo DONE >> /tmp/v9p.log ) &
HP=$!
prev=-1
for i in $(seq 1 200); do
  c=$(awk '/spi0.0/{print $2}' /proc/interrupts)
  if [ "$c" != "$prev" ]; then echo "$(date +%H:%M:%S) irq=$c" >> /tmp/v9q.log; prev=$c; fi
  kill -0 $HP 2>/dev/null || break
  sleep 0.3
done
kill $HP 2>/dev/null
echo "== irq =="; cat /tmp/v9q.log | head -30
echo "== step/irqtype =="; grep -E "step=|get_irq_type|IRQ type|chip state|error:|invalid irq" /tmp/v9p.log | head -15
echo "== mode =="; grep -E "set mode|1107" /tmp/v9p.log | head -6
chown -R k50:k50 /var/lib/goodixta
EOS
scp $SSHOPTS -O /tmp/v9probe.sh "$DEV:/tmp/v9probe.sh" >/dev/null 2>&1
for i in $(seq 1 20); do ssh $SSHOPTS "$DEV" 'chmod +x /tmp/v9probe.sh; /tmp/v9probe.sh' && break; sleep 4; done
