#!/bin/bash
# Run the stock (v2) host at full TA log level and capture the bring-up chain,
# to find exactly which check returns GF_ERROR_BAD_PARAMS (1003) on an empty store.
LOG=/tmp/v2dbg.log
cd /opt/goodixta || exit 1
: > "$LOG"
env GOODIXTA_PRESENCE=chip TA_LOG_LEVEL=5 GOODIXTA_POLL_MS=50 \
    ./bin/ta_host.v2 ./ta/goodixfp.ta presence 2 >> "$LOG" 2>&1
echo "=== rc=$? lines=$(wc -l < "$LOG") ==="
echo "--- bring-up region ---"
sed -n '1,120p' "$LOG" | grep -E 'LOAD|algo cfg|reinit|INIT|gf_ta|gf_secure_object|gf_fingerlist|gf_data_process|gf_base|errno=' | tail -60
echo "--- error tail ---"
grep -E '\[E\]|errno=10' "$LOG" | tail -40
