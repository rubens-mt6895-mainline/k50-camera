set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
cat > /tmp/v8dac.sh <<'EOS'
#!/bin/bash
cd /opt/goodixta
timeout 40 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SET_SCREEN_BYTE=0x51 DAC_FIX=1 ./bin/ta_host.v8 ./ta/goodixfp.ta presence 1 > /tmp/v8dac.log 2>&1
echo "== dacdump/dacfix =="; grep -E "dacdump|dacfix|reprogram" /tmp/v8dac.log | head -12
echo "== mode =="; grep -E "set mode|1107|FTD UP" /tmp/v8dac.log | head -10
echo "== step =="; grep -E "step=|get_irq_type" /tmp/v8dac.log | head -6
chown -R k50:k50 /var/lib/goodixta
EOS
scp $SSHOPTS -O /tmp/v8dac.sh "$DEV:/tmp/v8dac.sh" >/dev/null 2>&1
for i in $(seq 1 20); do ssh $SSHOPTS "$DEV" 'chmod +x /tmp/v8dac.sh; /tmp/v8dac.sh' && break; sleep 4; done
