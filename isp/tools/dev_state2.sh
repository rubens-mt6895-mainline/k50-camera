#!/bin/bash
set -u
uptime
echo "--- procs ---"
pgrep -af 'ta_host.v18|auth_run|ar20' | head -5
echo "--- tmp ---"
ls -l /tmp/ | head -12
echo "--- store ---"
ls -l /var/lib/goodixta/ | head
