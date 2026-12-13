#!/bin/bash
# Device-side: enroll 24 templates with MODE_IMAGE (v187), streamed to /tmp/en24.log
pkill -f 'ta_host.v1[0-9]+ .*enroll' 2>/dev/null
sleep 1
cp -f /var/lib/goodixta/finger_0_1.so /root/finger_0_1.so.before 2>/dev/null
cd /opt/goodixta || exit 1
export TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=900 TA_MIN_TPL=24 TA_POLL_MS=700
setsid nohup timeout 1500 ./bin/ta_host.v187 ./ta/goodixfp.ta enroll 40 >/tmp/en24.log 2>&1 &
sleep 6
echo "STARTED pids:"; pgrep -af 'ta_host.v187 .*enroll'
echo "--- first lines ---"; head -12 /tmp/en24.log
