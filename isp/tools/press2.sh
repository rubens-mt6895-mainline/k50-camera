set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'cat > /tmp/press2.sh <<"EOS"
#!/bin/bash
cd /opt/goodixta
rm -f /tmp/pt2.log /tmp/irq2.log
( timeout 300 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip ./bin/ta_host ./ta/goodixfp.ta enroll 1 > /tmp/pt2.log 2>&1 ; echo DONE >> /tmp/pt2.log ) &
HP=$!
prev=-1
for i in $(seq 1 1200); do
  c=$(awk "/spi0.0/{print \$2}" /proc/interrupts)
  if [ "$c" != "$prev" ]; then echo "$(date +%H:%M:%S) irq=$c" >> /tmp/irq2.log; prev=$c; fi
  sleep 0.25
done
wait $HP 2>/dev/null
chown -R k50:k50 /var/lib/goodixta
echo "== irq deltas =="; head -30 /tmp/irq2.log; echo "== tail log =="; tail -5 /tmp/irq2.log
echo "== host irq_type values =="; grep -o "irq_type=0x[0-9a-f]*" /tmp/pt2.log | sort | uniq -c
echo "== press/wait lines =="; grep -E "waiting for finger|PRESS|finger (down|up)|no finger|irq_type" /tmp/pt2.log | tail -12
EOS
chmod +x /tmp/press2.sh; /tmp/press2.sh'
