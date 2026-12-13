#!/bin/sh
# fp_fdt_ab.sh [waits] [timeout_ms] [hold_s]
#
# A/B experiment for the finger-detect mechanism, no human press involved:
#   phase 1  power-cycle the sensor rail, then measure the INT line with gf_wait
#            (= the "unarmed" signature: free-running ~50 Hz edges, or silence)
#   phase 2  arm with TA command 1076 (GF_CMD_FDT_DOWN_TIMEOUT) inside a held TA
#            session, then measure again (= the "armed/parked" signature)
#   phase 3  release the TA session, measure once more (does it un-park?)
#
# gf_wait uses the driver's own WAIT_FINGER ioctl: a timeout means the line was
# quiet for the whole window, an immediate return means an edge arrived.
W=${1:-8}
T=${2:-1500}
HOLD=${3:-45}
P=/sys/bus/spi/devices/spi0.0/powered
L=/home/k50/fp_fdt_ab.log

IRQ() {
	grep -a "spi0.0" /proc/interrupts | sed "s/.*://" | sed "s/mt-eint.*//" |
		awk '{ s = 0; for (i = 1; i <= NF; i++) s += $i; print s }'
}

echo "### start $(date +%H:%M:%S) powered=$(cat $P) reset_level=$(cat /sys/bus/spi/devices/spi0.0/reset_level) irq=$(IRQ)"
echo "### phase 1: power-cycle the rail"
echo 0 > $P
sleep 2
echo 1 > $P
sleep 2
echo "--- after power-cycle irq=$(IRQ)"
/root/gf_wait $W $T
echo "--- irq=$(IRQ)"

echo "### phase 2: arm with 1076 (hold ${HOLD}s)"
pkill -x ta_host 2>/dev/null
sleep 1
cd /opt/goodixta || exit 1
TA_SEND_CMD=1076 TA_SEND_ARG="0x60:60000" TA_SEND_ONLY=1 TA_SEND_HOLD=$HOLD \
	TA_LOG_LEVEL=4 GOODIXTA_QUIET=1 timeout --foreground 120 \
	/root/ta_host.v98 ta/goodixfp.ta d > $L 2>&1 &
H=$!
i=0
while [ $i -lt 40 ]; do
	grep -q "sendcmd" $L && break
	sleep 1
	i=$((i + 1))
done
echo "--- probe line after ${i}s:"
grep -a "sendcmd" $L | head -2 | cut -c1-200
if grep -q "FAULT\|1085" $L; then
	echo "!! bring-up failed: $(grep -a -m1 '1085\|FAULT' $L | cut -c1-170)"
else
	/root/gf_wait $W $T
	echo "--- armed irq=$(IRQ)"
fi
kill $H 2>/dev/null
wait $H 2>/dev/null

sleep 2
echo "### phase 3: after the TA session closed"
/root/gf_wait $W $T
echo "--- irq=$(IRQ)"
echo "### probe log"
grep -a "sendcmd\|PRE_ENROLL\|SET_ACTIVE\|SCREEN_ON\|FAULT\|1085\|daemon up" $L | cut -c1-300
