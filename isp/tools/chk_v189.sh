#!/bin/bash
L=/root/v189_auth.log
echo "running: $(pgrep -c ta_host.v189 2>/dev/null || echo 0)"
tail -6 "$L" 2>/dev/null
