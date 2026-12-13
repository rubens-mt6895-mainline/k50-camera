#!/bin/sh
# run_verify_long.sh -- long-budget FP_VERIFY run for a hands-on MATCH test.
#
# Same as /opt/goodixta/run_verify_real.sh but with a budget long enough for a
# human to walk to the phone and press: 180 s, up to 40 presses, log kept in
# /home/k50/fp_verify_long_<HHMMSS>.txt.  Run it inside a konsole window on the
# device screen (k50 user) so the RESULT line is visible, and remember
# /usr/local/bin/goodix-fp-syncslots must have been run after the enrollment
# (otherwise gf_ta_load_finger aborts with 1034 and every press is NOT_MATCH).
cd /opt/goodixta || exit 1
LOG=/home/k50/fp_verify_long_$(date +%H%M%S).txt
echo "=== FP_VERIFY 180s, 40 presses -> $LOG ==="
sudo FP_VERIFY=1 FP_VERIFY_SECS=180 TA_LOG_LEVEL=4 \
	./bin/ta_host ta/goodixfp.ta auth 40 > "$LOG" 2>&1
rc=$?
echo "###### RESULT: exit=$rc ######"
grep -a "MATCH" "$LOG" | head -5
grep -a "\[auth\] done" "$LOG" | tail -2
echo "[窗口保留]"
sleep 3600
