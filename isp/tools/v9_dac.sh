set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
for i in $(seq 1 20); do scp $SSHOPTS -O /mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin/ta_host.v9 "$DEV:/opt/goodixta/bin/ta_host.v9" >/dev/null 2>&1 && break; sleep 4; done
cat > /tmp/v9run.sh <<'EOS'
#!/bin/bash
cd /opt/goodixta
chmod +x bin/ta_host.v9
timeout 40 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SET_SCREEN_BYTE=0x51 DAC_AFTER_INIT=1 DAC_REPROG=1 ./bin/ta_host.v9 ./ta/goodixfp.ta presence 1 > /tmp/v9.log 2>&1
echo "== dac =="; grep -E "dacdump|dacfix|\[dac\]" /tmp/v9.log | head -20
echo "== mode =="; grep -E "set mode|1107|FTD UP" /tmp/v9.log | head -8
chown -R k50:k50 /var/lib/goodixta
EOS
scp $SSHOPTS -O /tmp/v9run.sh "$DEV:/tmp/v9run.sh" >/dev/null 2>&1
for i in $(seq 1 20); do ssh $SSHOPTS "$DEV" 'chmod +x /tmp/v9run.sh; /tmp/v9run.sh' && break; sleep 4; done
