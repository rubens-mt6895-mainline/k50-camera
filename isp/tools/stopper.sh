#!/bin/bash
pkill -f 'ta_host.v1[0-9]+ ' 2>/dev/null
sleep 1
echo "=== stopped ==="
pgrep -af 'ta_host.v1[0-9]+ ' || echo none
echo "=== store ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g'
mkdir -p /root/store_1108
cp -a /var/lib/goodixta/finger_*.so /var/lib/goodixta/asp_template_* /var/lib/goodixta/auth_token_0.so /root/store_1108/ 2>/dev/null
echo "=== packed ==="
cd /root && tar czf /root/store_1108.tgz store_1108 && ls -l /root/store_1108.tgz
