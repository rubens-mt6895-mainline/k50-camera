#!/bin/bash
# Device-side: stop leftovers, then run 6 sequential auth attempts in background.
set -u
pkill -f 'ta_host.v18' 2>/dev/null
sleep 1
setsid nohup bash /tmp/ar6.sh >/dev/null 2>&1 </dev/null &
sleep 2
pgrep -af 'ar6.sh|ta_host.v186' | head -3
echo LAUNCHED
