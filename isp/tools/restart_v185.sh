#!/bin/bash
# Device-side: stop any enrollment, then start v185 (heavy 1107 recovery).
set -u
pkill -f 'ta_host.v18[0-9] .*enroll' 2>/dev/null
sleep 1
chmod 755 /opt/goodixta/bin/ta_host.v185
md5sum /opt/goodixta/bin/ta_host.v185
bash /opt/goodixta/start_v183_enroll.sh /opt/goodixta/bin/ta_host.v185 36
