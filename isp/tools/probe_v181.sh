#!/bin/bash
# Device-side: run v181 probe and show bring-up / slot seed lines.
cd /opt/goodixta || exit 1
timeout 90 runuser -u k50 -- env TA_LOG_LEVEL=5 GOODIXTA_PRESENCE=chip \
	./bin/ta_host.v181 ./ta/goodixfp.ta probe > /tmp/probe181.log 2>&1
echo "exit=$?"
grep -aE 'reinit|seed:|PROBE|probe' /tmp/probe181.log | head -30
