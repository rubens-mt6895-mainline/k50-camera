set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'cat > /tmp/press3.sh <<"EOS"
#!/bin/bash
cd /opt/goodixta
rm -f /tmp/pt3.log /tmp/irq3.log
( timeout 600 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip ./bin/ta_host ./ta/goodixfp.ta enroll 3 > /tmp/pt3.log 2>&1 ; echo DONE >> /tmp/pt3.log ) &
HP=$!
prev=-1
for i in $(seq 1 2400); do
  c=$(awk "/spi0.0/{print \$2}" /proc/interrupts)
  if [ "$c" != "$prev" ]; then echo "$(date +%H:%M:%S) irq=$c" >> /tmp/irq3.log; prev=$c; fi
  if ! kill -0 $HP 2>/dev/null; then break; fi
  sleep 0.25
done
kill $HP 2>/dev/null
chown -R k50:k50 /var/lib/goodixta
echo "== irq change points =="; cat /tmp/irq3.log | head -60
echo "== irq_type histogram =="; grep -o "irq_type=0x[0-9a-f]*" /tmp/pt3.log | sort | uniq -c
echo "== events =="; grep -E "PRESS detected|waiting for finger|FINGER|DOWN|UP\[|template|ENROLL status|SAVE" /tmp/pt3.log | tail -20
EOS
chmod +x /tmp/press3.sh; /tmp/press3.sh'
