set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
SRC=/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin/ta_host.v10
for i in $(seq 1 20); do
  scp $SSHOPTS -O "$SRC" "$DEV:/opt/goodixta/bin/ta_host.v10" >/tmp/scp10.err 2>&1 && break
  sleep 4
done
cat > /tmp/v10run.sh <<'EOS'
#!/bin/bash
cd /opt/goodixta
chmod +x bin/ta_host.v10
timeout 45 env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_SET_SCREEN_BYTE=0x51 DAC_TRIM=1 ./bin/ta_host.v10 ./ta/goodixfp.ta presence 1 > /tmp/v10.log 2>&1
echo "== bringup =="; grep -E "^\S*\[reinit\]" /tmp/v10.log | head -12
echo "== regs =="; grep -E "\[regs |\[regwr|\[dacseq" /tmp/v10.log
echo "== mode =="; grep -E "set mode|1107|dac validity" /tmp/v10.log | head -8
echo "== tail =="; tail -5 /tmp/v10.log
chown -R k50:k50 /var/lib/goodixta
EOS
scp $SSHOPTS -O /tmp/v10run.sh "$DEV:/tmp/v10run.sh" >/dev/null 2>&1
for i in $(seq 1 20); do ssh $SSHOPTS "$DEV" 'chmod +x /tmp/v10run.sh; /tmp/v10run.sh' && break; sleep 4; done
