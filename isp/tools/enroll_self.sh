#!/bin/bash
# 指纹录入 —— 自助入口（k50 用户直接运行，不需要 root，不需要电脑）
# 用法：在终端里跑 bash /opt/goodixta/enroll_self.sh [按压次数，默认 12]
#        或直接点桌面图标「指纹录入」
#
# 提示音：两声升调 = 请把手指按住；一声低音 = 可以抬起；三声升调 = 完成
set -u

DIR=/opt/goodixta
HOST=$DIR/bin/ta_host.v177
TA=$DIR/ta/goodixfp.ta
CUES=$DIR/cues
N=${1:-12}
LOG=$HOME/fp_enroll_last.log
VC="env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus"

say() { printf '%s\n' "$*"; }
beep() { [ -r "$CUES/$1.wav" ] && su -s /bin/sh "$(id -un)" -c "$VC pw-play $CUES/$1.wav" >/dev/null 2>&1 || true; }

say "=============================================="
say "            K50 指纹录入"
say "=============================================="
say ""

if [ ! -x "$HOST" ]; then
	say "[错误] 找不到 $HOST"
	read -r -p "按回车关闭..." _
	exit 1
fi

# ---- 环境自检 ----------------------------------------------------------
if [ ! -r /dev/goodix_fp ] || [ ! -w /dev/goodix_fp ]; then
	say "[环境] /dev/goodix_fp 不可读写（当前 $(ls -l /dev/goodix_fp 2>&1)）"
	say "        尝试修复权限（需要 root，可能会要求密码）..."
	sudo chmod 666 /dev/goodix_fp 2>/dev/null || say "        修复失败：请先执行 sudo chmod 666 /dev/goodix_fp"
fi

if [ ! -w /var/lib/goodixta ]; then
	say "[环境] /var/lib/goodixta 不可写，尝试修复..."
	sudo chown -R "$(id -un)":"$(id -gn)" /var/lib/goodixta 2>/dev/null || true
fi

say "已存入的指纹："
FPFILES=$(ls /var/lib/goodixta/finger_*.so 2>/dev/null || true)
if [ -n "$FPFILES" ]; then
	printf '%s\n' "$FPFILES" | sed 's/^/    /'
else
	say "    （无）"
fi
say ""
say "这次会请你按压 $N 次（攒够 10 次就自动收尾）。"
say "听到【两声升调】就把手指按在指纹区并按住约 2 秒；"
say "听到【一声低音】再抬起，等下一次提示。"
say "整个过程大约 1 分钟，别中途走开。"
say ""
read -r -p "准备好了按回车开始（Ctrl+C 取消）..." _

# ---- 音量与提示音 ------------------------------------------------------
$VC wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.25 >/dev/null 2>&1 || true

# ---- 后台提示音监听 ----------------------------------------------------
: > "$LOG"
CAT=$(mktemp)
cat > "$CAT" <<'EOS'
#!/bin/bash
LOG=$1
VC="env XDG_RUNTIME_DIR=/run/user/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus"
beep() { su -s /bin/sh "$(id -un)" -c "$VC pw-play /opt/goodixta/cues/$1.wav" >/dev/null 2>&1 || true; }
tail -n0 -F "$LOG" 2>/dev/null | while read -r line; do
	case "$line" in
	*"waiting for finger"*) beep press ;;
	*"PRESS detected"*) beep lift ;;
	*"template saved"*) beep done ;;
	esac
done
EOS
chmod +x "$CAT"
setsid "$CAT" "$LOG" >/dev/null 2>&1 < /dev/null &
WATCH=$!

cleanup() {
	kill "$WATCH" 2>/dev/null
	pkill -f "[t]ail -n0 -F $LOG" 2>/dev/null
	rm -f "$CAT"
}
trap cleanup EXIT INT TERM

# ---- 跑录入 ------------------------------------------------------------
env GOODIXTA_QUIET=1 TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=${FP_PG_TIMEOUT:-90} \
	TA_SEVEN_FIRST=1 TA_DAC_FROM_OTP=1 TA_MIN_TPL=10 TA_LOG_LEVEL=5 TA_POLL_MS=700 \
	"$HOST" "$TA" enroll "$N" >> "$LOG" 2>&1
RC=$?
sleep 1
cleanup
trap - EXIT

# ---- 结果 --------------------------------------------------------------
say ""
GOT=$(grep -c "template saved" "$LOG" 2>/dev/null || true)
TPL=$(grep -o "tplcheck prev=[0-9]* tpl=[0-9]*" "$LOG" 2>/dev/null | tail -1)
SAVE=$(grep -o "SAVE final status=[0-9]*" "$LOG" 2>/dev/null | tail -1)
FILES=$(ls /var/lib/goodixta/finger_*.so 2>/dev/null | wc -l)

if [ "$FILES" -gt 0 ] || [ "${GOT:-0}" -gt 0 ]; then
	beep done
	say "✅ 录入成功。"
	say "   最后一次进度：${TPL:-无}"
	say "   ${SAVE:-}"
	say "   已存储指纹文件："
	ls -l /var/lib/goodixta/finger_*.so 2>/dev/null | sed 's/^/    /'
	say ""
	say "下一步可以用它来解锁/验证："
	say "   在终端里试： fprintd-verify   （或 goodix-fp-status）"
else
	beep lift
	say "❌ 这次没有录入成功（返回码 $RC）。"
	say "   最后一次进度：${TPL:-无}"
	say "   ${SAVE:-}"
	say ""
	say "   常见原因：按得太轻/太短、手指太干、位置偏离传感器中心。"
	say "   完整日志：$LOG"
fi
say ""
read -r -p "按回车关闭窗口..." _
