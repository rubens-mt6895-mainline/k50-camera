#!/bin/bash
# fp_unlock_test.sh -- guided real-finger test of the exact capture path that
# the lock-screen PAM step uses (single-shot mode: one Enter = one capture).
#
# Run it as root in a konsole window on the device:
#
#   setsid runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 \
#       WAYLAND_DISPLAY=wayland-0 DISPLAY=:1 XAUTHORITY=$(ls /run/user/1000/xauth_* | head -1) \
#       DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/1000/bus \
#       konsole --workdir /home/k50 -p tabtitle="K50 指纹读取测试" \
#       -e /home/k50/fp_unlock_test.sh
#
# Each round runs the production helper once; the helper takes exactly one
# capture per invocation, so the "press Enter" below IS the capture trigger --
# the same thing the lock screen does when you submit an empty password.
set -u

N=${1:-8}
# The helper keeps its runtime files in root-only /run; running as k50 we point
# it at our own diagnostics instead (a log failure never changes the verdict).
LOG=/home/k50/fp_unlock_test.log
TAIL=/home/k50/fp_unlock_test.tail

cat <<'TXT'
==========================================================
 K50 指纹读取测试（与锁屏解锁是同一条链路 / 单次采集模式）
==========================================================
 每一轮做一件事：
   1) 把手指按住机身侧边的指纹传感器，贴稳、别滑动、别松手；
   2) 保持按住的同时按一次回车 —— 这一次回车就是一次指纹采集；
   3) 一次采集发生在按回车之后约 4~5 秒（要先唤醒传感器），
      所以按住之后心里数到 6 再抬手指，然后进入下一轮。
 密码登录不受影响：锁屏上直接输密码回车，立刻验证。
==========================================================
TXT
read -r -p "准备好了按回车开始（默认 $N 轮）… " _ || true

hit=0
total=0
for i in $(seq 1 "$N"); do
	echo
	echo "──── 第 $i/$N 轮 ────"
	read -r -p "  按住传感器（保持不动），然后按回车采集… " _ || true
	: > "$LOG"
	T0=$(date +%s%3N)
	PAM_USER=k50 FP_PAM_VERBOSE=1 FP_PAM_LOG="$LOG" FP_PAM_TAIL="$TAIL" \
		FP_PAM_STATE=/home/k50/fp_unlock_test.state \
		/usr/local/bin/goodix-fp-pam
	rc=$?
	ms=$(( $(date +%s%3N) - T0 ))

	st=$(grep -o "final status=[0-9-]*" "$TAIL" 2>/dev/null | tail -1 | cut -d= -f2)
	seen="no"
	grep -q "finger image taken" "$LOG" && seen="yes"
	# A real finger image is status 0 (compared) or 1064 (compared, no match);
	# 1094 means the frame was empty / rejected as too-fast.
	case "$st" in
		0|1064) frame="真实指纹图（status=$st）" ;;
		1094)   frame="空帧 / 太快（status=1094）" ;;
		*)      frame="status=${st:-无}" ;;
	esac
	total=$((total + 1))
	if [ "$rc" = 0 ]; then
		hit=$((hit + 1))
		echo "   ★ 命中！指纹被识别（$frame, ${ms}ms）"
	else
		echo "   ✗ 未命中（$frame, 真实指纹图=$seen, ${ms}ms）"
	fi
done

echo
echo "=========================================="
echo " 结果：$hit/$total 命中（历史经验：每次按压 20%~30%）"
echo "=========================================="
if [ "$hit" -gt 0 ]; then
	echo " ✔ 指纹读取链路可用：锁屏上「按住传感器 + 按回车」即可解锁。"
else
	echo " ℹ 一次都没命中时的排查线索（看上面每轮的括号）："
	echo "   * 全都是「空帧 / 太快」= 手指没在采集那一刻贴稳 -> 贴稳后再按回车；"
	echo "   * 出现过「真实指纹图」= 采集正常，只是算法没认出 -> 换手指位置多试几轮。"
fi
echo " 日志：$LOG   帧详情：$TAIL"
read -r -p "按回车关闭窗口… " _ || true
