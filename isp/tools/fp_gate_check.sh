#!/bin/sh
# fp_gate_check.sh [seconds]
#
# Two things, both without any human press:
#  A) bring-up health A/B: is the GF_ERROR_SENSOR_HAS_CHANGED(1085)+SEGV failure we
#     keep hitting caused by the files today's failed sessions re-wrote
#     (gf_fdt_base.so, gf_asp_version_info_0.so)?  Bring up once as-is, then move
#     those aside and bring up again.
#  B) gate validation: run the v94 daemon (real-image gate) with a verbose log and
#     NO finger for <seconds>.  Expected: every poll reports "no finger yet", zero
#     frames credited, and the trustlet's own FDT verdict says "finger is up".
#     That is the reference signature a real touch has to break.
ST=/var/lib/goodixta
P=/sys/bus/spi/devices/spi0.0/powered
S=${1:-120}
L=/home/k50/fp_gate_nofinger.log

bringup() { # bringup <tag>  -> prints verdict, returns 0 if clean
	T=/home/k50/fp_bringup_$1.log
	echo 0 > $P; sleep 2; echo 1 > $P; sleep 1
	cd /opt/goodixta || return 1
	TA_SEND_CMD=1076 TA_SEND_ARG="0x60:1000" TA_SEND_ONLY=1 TA_LOG_LEVEL=4 \
		GOODIXTA_QUIET=1 timeout --foreground 90 /root/ta_host.v98 \
		ta/goodixfp.ta d > $T 2>&1
	if grep -q "FAULT\|1085" $T; then
		echo "  bringup $1: FAILED  $(grep -a -m1 '1085\|FAULT' $T | cut -c1-150)"
		return 1
	fi
	if grep -q "sendcmd" $T; then
		echo "  bringup $1: clean   $(grep -a -m1 sendcmd $T | cut -c1-90)"
		return 0
	fi
	echo "  bringup $1: no probe line (log $(wc -l < $T) lines)"
	return 1
}

pkill -x ta_host 2>/dev/null
sleep 1
echo "### step A: bring-up health"
if bringup asis; then
	echo "  -> files as-is are fine"
else
	echo "  -> moving the freshly written state aside and retrying"
	D=$ST/_aside_$(date +%Y%m%d-%H%M%S)
	mkdir -p $D
	for f in gf_fdt_base.so gf_asp_version_info_0.so; do
		[ -f $ST/$f ] && mv -f $ST/$f $D/ && echo "     moved $f -> $D"
	done
	bringup aside
fi

echo "### step B: v94 gate, ${S}s, no finger"
echo 0 > $P; sleep 2; echo 1 > $P; sleep 1
cd /opt/goodixta || exit 1
TA_ROUND_MS=2500 TA_ARM_SETTLE_MS=1500 TA_VERBOSE_FRAMES=1 \
	TA_STATE_FILE=/tmp/goodix-fp.state TA_LOG_LEVEL=4 GOODIXTA_QUIET=1 \
	timeout --foreground $S /root/ta_host.v94 ta/goodixfp.ta d > $L 2>&1
echo "--- marker counts"
for k in "no finger yet" "dac value is error" "NEED_RESET" "SENSOR_HAS_CHANGED" \
	"FAULT" "finger is up" "FDT_isTouchedByFinger" "gf_fdt_get_event_type" \
	"preprocess_success_count" "get user id" "MATCH"; do
	printf "  %-26s %s\n" "$k" "$(grep -a -c "$k" $L)"
done
echo "--- [fp] lines"
grep -a "\[fp\]" $L | head -25
echo "--- trustlet FDT verdicts"
grep -a "FDT_isTouchedByFinger\|finger is up\|fdt_ret" $L | head -8 | cut -c1-200
echo "--- log $L ($(wc -l < $L) lines)"
