#!/bin/bash
# Device-side: auth window with v189 (DAC fast-reload in auth path), 24-template finger
pkill -f 'ta_host.v1[0-9]+ .*enroll' 2>/dev/null
pkill -f 'ta_host.v1[0-9]+ .*auth' 2>/dev/null
sleep 1
cd /opt/goodixta || exit 1
export TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip TA_POLL_MS=700 TA_MIN_TPL=24
setsid nohup timeout 260 ./bin/ta_host.v189 ./ta/goodixfp.ta auth 500 >/tmp/auth_v2.log 2>&1 &
sleep 5
echo "STARTED:"; pgrep -af 'ta_host.v189 .*auth'
echo "--- head ---"; grep -aE 'thr:|loader\] valid|finger list@|init done' /tmp/auth_v2.log | tail -6
