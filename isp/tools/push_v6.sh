#!/usr/bin/env bash
set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
LOCAL=/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin/ta_host.v6

ssh $SSHOPTS "$DEV" 'pkill -f "ta_host" 2>/dev/null; sleep 1; mkdir -p /opt/goodixta/bin /opt/goodixta/ta' || exit 1

for i in $(seq 1 20); do
	scp $SSHOPTS -O "$LOCAL" "$DEV:/opt/goodixta/bin/ta_host.v6" && break
	echo "scp retry $i"; sleep 4
done

ssh $SSHOPTS "$DEV" 'cat > /tmp/v6run.sh' <<'SH'
#!/bin/sh
cd /opt/goodixta || exit 1
chmod +x ./bin/ta_host.v6
export TA_LOG_LEVEL=5 TA_KEEP_TAIL=1 GOODIXTA_PRESENCE=chip
timeout 60 ./bin/ta_host.v6 ./ta/goodixfp.ta presence 2 > /tmp/v6.log 2>&1
echo "== rc=$? =="
grep -c "step=" /tmp/v6.log || echo "step= lines: 0"
grep -m5 "step=" /tmp/v6.log
echo "-- get_irq_type --"
grep -c "get_irq_type" /tmp/v6.log || echo "0"
grep -m5 "get_irq_type" /tmp/v6.log
echo "-- irq_type hist --"
grep -o "irq_type=0x[0-9a-f]*" /tmp/v6.log | sort | uniq -c
echo "-- key lines --"
grep -E "INIT_FINISHED|PRE_ENROLL|SCREEN_ON|max_fingers|presence\]" /tmp/v6.log | head -12
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
SH

ssh $SSHOPTS "$DEV" 'sh /tmp/v6run.sh'
