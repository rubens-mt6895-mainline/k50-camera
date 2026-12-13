#!/bin/bash
# install_fp_shortcut.sh - 把「指纹录入」入口接到 v168 自动闸门（2026-10-30 修订）
#
# 现场事实（改版依据，2026-10-31 00:15 实测）：
#   * 桌面环境是 **GNOME + Wayland**（XDG_CURRENT_DESKTOP=GNOME），不是 KDE；
#     `gsettings get org.gnome.desktop.background show-desktop-icons` = false，
#     也没装 DING/desktop-icons 扩展 ⇒ **桌面上的 .desktop 永远不显示**，
#     用户真正的快捷方式是 GNOME dash 里的 `favorite-apps`。
#   * 用户一直点的菜单项是 **用户级** `~/.local/share/applications/k50-fp-enroll.desktop`
#     （Name=指纹录入, Exec=bash /opt/goodixta/fp_enroll.sh, Terminal=true）；
#     系统级 /usr/share/applications 里新建同名项只会多出一个「录入指纹」，不是他点的那种。
#
# 因此本脚本改为：更新那一个用户级入口 + 把它钉进 dash，并清理上一版放错位置的桌面图标。
# 用法：scp 到设备后 `bash install_fp_shortcut.sh`
set -eu

DEV=/opt/goodixta
USER_DESK=/home/k50/.local/share/applications
STAMP=$(date +%Y%m%d-%H%M%S)

install -d -m 0755 "$DEV" "$USER_DESK"

# ---------------------------------------------------------------- 录入主脚本
cat > "$DEV/fp_enroll_gate.sh" <<'EOF_GATE'
#!/bin/bash
# fp_enroll_gate.sh - K50 指纹录入（v168 press gate 版）
# 判据来源：docs/FINGERPRINT_REGFIX_20261028.md §11.8（帧均值 <136 = 手指在位）
set -u
cd /opt/goodixta || { echo "找不到 /opt/goodixta"; sleep 30; exit 1; }
V=${FP_HOST_VER:-v168}
HOST=./bin/ta_host.$V
TA=./ta/goodixfp.ta
STAMP=$(date +%Y%m%d-%H%M%S)
LOG=/tmp/enroll_gate_$STAMP.log
[ -x "$HOST" ] || { echo "FATAL: $HOST 不存在"; sleep 30; exit 1; }
echo "=================================================="
echo "  K50 指纹录入（v168 自动等手指）"
echo "=================================================="
echo
echo "  怎么做：看到 \"PGWATCH: waiting for finger\" 就把手指"
echo "          平按在侧面电源键传感器上 1 秒，然后松开；"
echo "          等下一轮提示出现再按，重复约 16 次。"
echo
echo "  不用管抬手时机 —— 只有手指在传感器上时才会抓帧。"
echo
echo "  日志：$LOG"
echo "=================================================="
echo
read -r -p "准备好了按回车开始（Ctrl+C 取消）... " _ || true
echo
env TA_PGWATCH=1 PG_TIMEOUT=120 PGW_ENTER=136 TA_MIN_TPL=10 \
	TA_DAC_FROM_OTP=1 TA_LOG_LEVEL=3 GOODIXTA_QUIET=1 \
	"$HOST" "$TA" enroll 40 2>&1 | tee "$LOG"
rc=${PIPESTATUS[0]}
echo
echo "=== done rc=$rc ==="
echo "已生成的模板："
ls -l /var/lib/goodixta/finger_*.so 2>/dev/null || echo "  (没有 finger_*.so —— 按压次数不足或被跳过)"
read -n1 -r -p '按任意键关闭' _ || true
EOF_GATE

# ---------------------------------------------------------------- 终端启动器（备用，手敲用）
cat > /usr/local/bin/k50-fp-enroll <<'EOF_LAUNCH'
#!/bin/sh
# k50-fp-enroll - 命令行入口：开一个终端跑 v168 自动闸门录入。
set -u
SCRIPT=/opt/goodixta/fp_enroll_gate.sh
[ -x "$SCRIPT" ] || { echo "FATAL: $SCRIPT 缺失" >&2; sleep 15; exit 1; }
if [ -t 0 ] || [ -t 1 ]; then exec /bin/bash "$SCRIPT" "$@"; fi
PAYLOAD="/bin/bash $SCRIPT $* 2>&1 | tee -a /tmp/enroll_gate_console.log; rc=\${PIPESTATUS[0]}; echo; echo \"=== done rc=\$rc ===\"; read -n1 -r -p '按任意键关闭' _"
for t in x-terminal-emulator gnome-terminal konsole xfce4-terminal xterm; do
	if command -v "$t" >/dev/null 2>&1; then
		case "$t" in
		konsole|xterm|xfce4-terminal) exec "$t" -e /bin/bash -c "$PAYLOAD" ;;
		*) exec "$t" -- /bin/bash -c "$PAYLOAD" ;;
		esac
	fi
done
echo "FATAL: 没有找到可用终端" >&2
sleep 30
exit 1
EOF_LAUNCH

chmod 0755 "$DEV/fp_enroll_gate.sh" /usr/local/bin/k50-fp-enroll

# ---------------------------------------------------------------- 用户级菜单项（用户实际点的那一个）
OLD=$USER_DESK/k50-fp-enroll.desktop
[ -f "$OLD" ] && cp -a "$OLD" "$OLD.v130-$STAMP.bak"

cat > "$OLD" <<'EOF_DESK'
[Desktop Entry]
Type=Application
Name=指纹录入
Name[en]=Enroll fingerprint (auto press gate)
Comment=K50 指纹录入：自动等手指（帧均值 <136），按住 1 秒松开，约 16 次
Exec=bash /opt/goodixta/fp_enroll_gate.sh
Icon=input-touchpad
Terminal=true
Categories=System;Security;
Keywords=fingerprint;goodix;enroll;
EOF_DESK
chown k50:k50 "$OLD"
chmod 0755 "$OLD"

# ---------------------------------------------------------------- 清理上一版放错位置的图标
# GNOME 不显示桌面图标；且真正的桌面目录是 /home/k50/桌面（中文），不是 ~/Desktop。
rm -f /usr/share/applications/k50-fp-enroll.desktop
rm -f "/home/k50/Desktop/录入指纹.desktop"
command -v update-desktop-database >/dev/null 2>&1 && \
	update-desktop-database "$USER_DESK" /usr/share/applications >/dev/null 2>&1 || true

echo "installed:"
ls -l "$DEV/fp_enroll_gate.sh" /usr/local/bin/k50-fp-enroll "$OLD"
[ -f "$(ls -1t $USER_DESK/*.bak 2>/dev/null | head -1)" ] && echo "backup: $(ls -1t $USER_DESK/*.bak | head -1)"
ls -l "/home/k50/Desktop/" 2>/dev/null | sed 's/^/  /'
