#!/bin/bash
# v179 no-press SAVE experiment: plant a synthetic finger node, then SAVE.
set -u
BIN=${1:-/opt/goodixta/bin/ta_host.v179}
cd /opt/goodixta || exit 1
: > /tmp/fake.log
TA_FAKE_SAVE=1 TA_LOG_LEVEL=5 timeout 120 "$BIN" ./ta/goodixfp.ta enroll 0 \
	> /tmp/fake.log 2>&1
echo "EXIT=$?"
echo "--- key lines ---"
grep -aE 'fake|BSS|finger list|SAVE|POST_ENROLL|PRE_ENROLL|status=' /tmp/fake.log | tail -40
echo "--- store ---"
ls -l /var/lib/goodixta
