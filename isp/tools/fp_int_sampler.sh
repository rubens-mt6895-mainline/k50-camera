#!/bin/bash
# fp_int_sampler.sh [outfile] [seconds]
# Samples the goodix INT line 5x/second so a real finger-down edge shows up as
# a burst: IRQ 98 is "mt-eint 136 Edge spi0.0"; /proc/interrupts column 2 is the
# CPU0 count for that line.  Also records the driver's finger/power state.
OUT="${1:-/home/k50/fp_int_press.log}"
DUR="${2:-300}"
END=$(( $(date +%s) + DUR ))
: > "$OUT"
while [ "$(date +%s)" -lt "$END" ]; do
    CNT=$(grep -a spi0.0 /proc/interrupts | head -1 | tr -s ' ' | cut -d' ' -f2)
    FING=$(cat /sys/bus/spi/devices/spi0.0/finger 2>/dev/null)
    PWR=$(cat /sys/bus/spi/devices/spi0.0/powered 2>/dev/null)
    printf '%s cnt=%s finger=%s pwr=%s\n' \
        "$(date +%H:%M:%S.%3N)" "${CNT:-?}" "${FING:-?}" "${PWR:-?}" >> "$OUT"
    sleep 0.2
done
