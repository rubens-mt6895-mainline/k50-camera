#!/bin/bash
# fp_fake_run.sh [seconds] [logfile]
# Control window: the daemon tells the trustlet "finger down" every poll (v94
# default) and only accepts a frame when the trustlet really preprocessed an
# image.  Compare its captures against the INT bursts from fp_int_sampler.sh.
cd /opt/goodixta || exit 1
DUR="${1:-300}"
LOG="${2:-/home/k50/fp_fake_press.log}"
PWR=/sys/bus/spi/devices/spi0.0/powered
pkill -x ta_host 2>/dev/null
sleep 1
echo 0 > "$PWR"; sleep 3; echo 1 > "$PWR"; sleep 2
TA_ROUND_MS=2500 TA_ARM_SETTLE_MS=1500 TA_VERBOSE_FRAMES=1 \
TA_STATE_FILE=/tmp/goodix-fp.state GOODIXTA_QUIET=1 TA_LOG_LEVEL=4 \
timeout --foreground "$DUR" /root/ta_host.v94 ta/goodixfp.ta d > "$LOG" 2>&1
echo "fake window done"
