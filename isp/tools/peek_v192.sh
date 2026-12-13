#!/bin/bash
L=/root/v192.log
echo "presses: $(grep -acE 'PRESS detected' "$L" 2>/dev/null)"
grep -aE 'v192 fid fix|tplcheck|finger list@|v191 renamed|early SAVE gid=0 fid=7|SAVE final|POST_ENROLL' "$L" 2>/dev/null | tail -12
echo "--- store ---"
ls -l /var/lib/goodixta/ | sed 's/  */ /g' | grep -aE 'asp_template|finger_0_7'
echo "--- running ---"
pgrep -af 'ta_host.v192' || echo stopped
