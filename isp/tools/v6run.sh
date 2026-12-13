#!/bin/sh
cd /opt/goodixta || exit 1
chmod +x ./bin/ta_host.v6
export TA_LOG_LEVEL=5 TA_KEEP_TAIL=1 GOODIXTA_PRESENCE=chip
timeout 60 ./bin/ta_host.v6 ./ta/goodixfp.ta presence 2 > /tmp/v6.log 2>&1
echo "== rc=$? =="
echo "-- step= count --"
grep -c "step=" /tmp/v6.log
grep -m5 "step=" /tmp/v6.log
echo "-- get_irq_type count --"
grep -c "get_irq_type" /tmp/v6.log
grep -m5 "get_irq_type" /tmp/v6.log
echo "-- irq_type hist --"
grep -o "irq_type=0x[0-9a-f]*" /tmp/v6.log | sort | uniq -c
echo "-- key lines --"
grep -E "INIT_FINISHED|PRE_ENROLL|SCREEN_ON|max_fingers|presence\]" /tmp/v6.log | head -12
chown -R k50:k50 /var/lib/goodixta 2>/dev/null
