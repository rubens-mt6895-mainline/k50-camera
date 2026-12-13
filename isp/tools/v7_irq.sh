set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
cat > /tmp/v7irq.sh <<'EOS'
#!/bin/bash
cd /opt/goodixta
rm -f /tmp/v7i.log /tmp/v7q.log
( timeout 90 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SET_SCREEN_BYTE=0x51 ./bin/ta_host.v7 ./ta/goodixfp.ta presence 1 > /tmp/v7i.log 2>&1; echo DONE >> /tmp/v7i.log ) &
HP=$!
prev=-1
for i in $(seq 1 300); do
  c=$(awk '/spi0.0/{print $2}' /proc/interrupts)
  if [ "$c" != "$prev" ]; then echo "$(date +%H:%M:%S) irq=$c" >> /tmp/v7q.log; prev=$c; fi
  kill -0 $HP 2>/dev/null || break
  sleep 0.3
done
kill $HP 2>/dev/null
echo "== irq change points =="; cat /tmp/v7q.log | head -40
echo "== taulog =="; grep -E "set mode|mode key|screen_on|step=|get_irq_type|irq_type=" /tmp/v7i.log | head -25
chown -R k50:k50 /var/lib/goodixta
EOS
scp $SSHOPTS -O /tmp/v7irq.sh "$DEV:/tmp/v7irq.sh" >/dev/null 2>&1
for i in $(seq 1 20); do ssh $SSHOPTS "$DEV" 'chmod +x /tmp/v7irq.sh; /tmp/v7irq.sh' && break; sleep 4; done
