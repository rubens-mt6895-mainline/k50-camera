#!/bin/bash
# Device-side: check state, then start v185 enrollment again.
set -u
echo "--- uptime/kernel ---"
uptime; uname -r
echo "--- fp dev ---"
ls -l /dev/goodix_fp 2>&1
echo "--- store ---"
ls -l /var/lib/goodixta/ 2>&1 | head
echo "--- running? ---"
pgrep -af 'ta_host.v1[0-9]+ .*enroll' || echo none
