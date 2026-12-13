#!/bin/bash
# fp_enroll_v130.sh - silent enrollment (no sound cue) for the real-press DAC test.
#
# v130 differs from the old k50-fp-enroll flow in two ways:
#   * NO enroll_cued.py / paplay: the host's own TA_PRESS prompt is the cue,
#     so there is no "ding" sound.  The operator watches the terminal.
#   * TA_DAC_FROM_OTP=1: after INIT_FINISHED and after SCREEN_ON the host
#     reprograms the sensor DAC from OTP and dumps 0x130/0x220/0x236/0x238/0x23a,
#     and dumps again before/after the first IRQ of each press -- this is what
#     tells us whether a REAL press drives the sensor into key-detect hold
#     (0x220 = 0x0bd8) and clears the 1107 DAC-invalid gate.
#
# Runs as root (store is root:root on this baseline), started from the desktop
# launcher /usr/local/bin/k50-fp-enroll.
set -u

cd /opt/goodixta || exit 1
HOSTV=${FP_HOST:-/opt/goodixta/bin/ta_host.v131}
LOG=/var/log/enroll130.log

echo "=================================================="
echo "  K50 fingerprint enrollment (v129, silent)"
echo "=================================================="
echo
echo "IMPORTANT: keep your finger OFF the sensor until you see"
echo "  'put finger on sensor, then press Enter'."
echo
echo "Procedure (watch the terminal, no sound cue):"
echo "  1) see 'put finger on sensor' -> put finger flat, press Enter"
echo "  2) see 'lift finger' -> lift, wait a moment"
echo "  3) repeat ~10-20 times until it says enroll done"
echo
read -r -p "Press Enter to begin..." x
echo

TA_PRESS=1 TA_LOG_LEVEL=4 GOODIXTA_QUIET=1 TA_DAC_FROM_OTP=1 TA_MIN_TPL=16 \
    "$HOSTV" ta/goodixfp.ta enroll 80 2>&1 | tee "$LOG"
rc=${PIPESTATUS[0]}

echo
echo "=================================================="
echo "  enroll process exited rc=$rc"
echo "  saved templates (finger_*.so):"
ls -l /var/lib/goodixta/finger_*.so 2>/dev/null || echo "    (none - no template was saved)"
echo "=================================================="
echo "[window stays open - press Enter to close]"
read -r _
