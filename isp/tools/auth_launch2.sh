#!/bin/bash
set -u
pkill -f 'ta_host.v18' 2>/dev/null
pkill -f 'auth_run' 2>/dev/null
sleep 1
setsid nohup bash /tmp/ar20.sh >/dev/null 2>&1 </dev/null &
sleep 3
echo "--- procs ---"
pgrep -af 'ar20|ta_host.v186' | head -5
echo "--- log ---"
grep -c ATTEMPT /tmp/auth3.log 2>/dev/null || echo "no log"
