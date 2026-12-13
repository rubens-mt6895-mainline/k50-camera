#!/bin/bash
ls -l /var/lib/goodixta/ | grep -E 'finger|auth_token'
echo "--- procs ---"
pgrep -af 'ta_host.v187' || echo STOPPED
