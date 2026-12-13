#!/bin/bash
pkill -f 'ta_host.v19[0-9] .*enroll' 2>/dev/null
sleep 1
pgrep -af ta_host || echo none
echo "--- store ---"
ls -l /var/lib/goodixta/ | sed 's/  */ /g'
