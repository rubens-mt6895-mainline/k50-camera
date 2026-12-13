#!/bin/sh
# fp_burst_test.sh [seconds]
# v99 burst daemon + INT sampling, unattended touch window.  The user only has
# to touch the sensor a few times; no keyboard, no rhythm.
SEC=${1:-360}
STAMP=$(date +%H%M%S)
P=/sys/bus/spi/devices/spi0.0/powered
cd /opt/goodixta || exit 1

say() { printf '\n=== %s ===\n' "$*"; }

cleanup() {
	[ -n "$IS" ] && kill "$IS" 2>/dev/null
	pkill -x ta_host 2>/dev/null
}
trap cleanup EXIT INT TERM

say "指纹免按键测试 v99（burst 模式）"
cat <<'EOF'
接下来 5 分钟里：
  * 把**录入的那根手指**按在背面指纹传感器上 3~4 次
  * 每次按住约 2 秒，再完全抬起
  * 不用敲键盘、不用管节奏、不用一直按
  * 想结束就先按一次，然后看最后的 BURST RESULT 行
EOF
say "10 秒后开始（先断电复位传感器）"
sleep 10

pkill -x ta_host 2>/dev/null
echo 0 > $P; sleep 2; echo 1 > $P; sleep 1

INTLOG=/home/k50/fp_int_burst_$STAMP.log
python3 /root/fp_int_sampler.py "$INTLOG" $((SEC + 20)) >/dev/null 2>&1 &
IS=$!

LOG=/home/k50/fp_burst_$STAMP.log
say "采集开始 $(date +%H:%M:%S) -- 现在开始按手指（按 3~4 次）"

TA_VERBOSE_FRAMES=1 TA_LOG_LEVEL=${TA_LOG_LEVEL:-3} \
TA_ROUND_MS=${TA_ROUND_MS:-2500} TA_ARM_SETTLE_MS=${TA_ARM_SETTLE_MS:-1500} \
TA_BURST_SETTLE_MS=${TA_BURST_SETTLE_MS:-400} TA_BURST_GAP_MS=${TA_BURST_GAP_MS:-800} TA_BURST_MAX=${TA_BURST_MAX:-6} \
TA_STATE_FILE=/tmp/goodix-fp.state GOODIXTA_QUIET=1 \
timeout --foreground $SEC /root/ta_host.v99 ta/goodixfp.ta d > "$LOG" 2>&1

say "采集结束 $(date +%H:%M:%S)"
M=$(grep -a -c 'MATCH #' "$LOG")
PN=$(grep -a -o 'preprocess_success_count=[0-9]*' "$LOG" | grep -v '=0' | wc -l)
BS=$(grep -a -c 'burst ' "$LOG")
FR=$(grep -a -c 'frame=' "$LOG")
echo "matches=$M  credited_frames=$FR  burst_rounds=$BS  preprocess_nonzero=$PN"
echo "verdicts:"
grep -a -o 'status=[0-9]* irq_type=0x[0-9a-f]*' "$LOG" | sort | uniq -c | head -8

say "INT 采样汇总（每行 = 每秒边沿数分布）"
python3 /root/fp_int_summary.py "$INTLOG" 2>&1 | head -30

say "把下面这一行发给助手"
echo "###### BURST RESULT: matches=$M credited=$FR burst=$BS preproc_nonzero=$PN ######"
echo "(日志 $LOG / $INTLOG)"
sleep 3600
