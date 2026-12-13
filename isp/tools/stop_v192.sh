#!/bin/bash
pkill -f 'ta_host.v192 .*enroll' 2>/dev/null
sleep 1
echo "=== key lines ==="
grep -aE 'finger list@|v191 renamed|early SAVE gid=0 fid=7|SAVE try gid=0 fid=7|SAVE final|POST_ENROLL status|ready save so' /root/v192.log | tail -12
echo "=== store ==="
ls -l /var/lib/goodixta/ | sed 's/  */ /g'
