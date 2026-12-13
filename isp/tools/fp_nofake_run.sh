#!/bin/bash
# fp_nofake_run.sh [seconds] [logfile]
# Honest mode: do NOT fake a finger-down event.  The trustlet keeps the sensor in
# its own finger-detect (FDT) mode -- observed as the 50 Hz idle edge stream
# stopping.  A real touch should then raise a genuine IRQ by itself.
#
# The rail power-cycle is MANDATORY before every host start: if the chip is left
# in the previous session's mode, the calibration sensor-id check fails
# (GF_ERROR_SENSOR_HAS_CHANGED 1085) and the trustlet segfaults at 0x427df0.
cd /opt/goodixta || exit 1
DUR="${1:-300}"
LOG="${2:-/home/k50/fp_nofake_press.log}"
PWR=/sys/bus/spi/devices/spi0.0/powered
pkill -x ta_host 2>/dev/null
sleep 1
echo 0 > "$PWR"; sleep 3; echo 1 > "$PWR"; sleep 2
TA_NO_MODE_FORCE=1 TA_NO_IRQ_SEED=1 \
TA_ROUND_MS=2500 TA_ARM_SETTLE_MS=1500 TA_VERBOSE_FRAMES=1 \
TA_STATE_FILE=/tmp/goodix-fp.state GOODIXTA_QUIET=1 TA_LOG_LEVEL=4 \
timeout --foreground "$DUR" /root/ta_host.v94 ta/goodixfp.ta d > "$LOG" 2>&1
echo "nofake window done"
