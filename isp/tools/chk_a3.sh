#!/bin/bash
set -u
ls -l /root/v188_auth3.log 2>/dev/null || echo "no log"
pgrep -af ta_host.v188 || echo "not running"
tail -5 /root/v188_auth3.log 2>/dev/null
