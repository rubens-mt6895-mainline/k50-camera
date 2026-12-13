set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
for i in $(seq 1 20); do
  scp $SSHOPTS -O /mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin/ta_host.v7 "$DEV:/opt/goodixta/bin/ta_host.v7" >/tmp/scp7.err 2>&1 && break
  sleep 4
done
cat > /tmp/v7run.sh <<'EOS'
#!/bin/bash
cd /opt/goodixta
chmod +x bin/ta_host.v7
for OFF in 0x31 0x51; do
  echo "=== TA_SET_SCREEN_BYTE=$OFF ==="
  timeout 40 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SET_SCREEN_BYTE=$OFF ./bin/ta_host.v7 ./ta/goodixfp.ta presence 1 2>&1 | grep -E "host\] screen_on|set mode sleep|fingerlist is null|screen_on status|INIT_FINISHED status" | head -8
done
chown -R k50:k50 /var/lib/goodixta
EOS
scp $SSHOPTS -O /tmp/v7run.sh "$DEV:/tmp/v7run.sh" >/dev/null 2>&1
for i in $(seq 1 20); do ssh $SSHOPTS "$DEV" 'chmod +x /tmp/v7run.sh; /tmp/v7run.sh' && break; sleep 4; done
