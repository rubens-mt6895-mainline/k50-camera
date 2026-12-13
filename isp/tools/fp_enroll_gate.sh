#!/bin/bash
# fp_enroll_gate.sh - K50 指纹录入（v174 press gate + 1107 分级恢复版）
# 判据来源：docs/FINGERPRINT_REGFIX_20261028.md §11.8（帧均值 <136 = 手指在位）
set -u
cd /opt/goodixta || { echo "找不到 /opt/goodixta"; sleep 30; exit 1; }
V=${FP_HOST_VER:-v174}
HOST=./bin/ta_host.$V
TA=./ta/goodixfp.ta
STAMP=$(date +%Y%m%d-%H%M%S)
LOG=/tmp/enroll_gate_$STAMP.log
[ -x "$HOST" ] || { echo "FATAL: $HOST 不存在"; sleep 30; exit 1; }

# 2026-10-31：系统搬到 image mode 后 /var/lib/goodixta 里的存储文件一度变成
# root:root，TA 于是报 1034/1035，录入直接抓不到东西。以当前用户身份探测一次，
# 不可写就明确说出来，别让人对着"按了没反应"猜。
if ! { [ -r /var/lib/goodixta ] && [ -w /var/lib/goodixta ]; }; then
	echo "FATAL: /var/lib/goodixta 不可读写（当前用户 $(id -un)）"
	echo "       修法：sudo chown -R k50:k50 /var/lib/goodixta"
	echo "       或重启（k50-fp-store.service 会在开机时自动修）"
	sleep 30
	exit 1
fi

echo "=================================================="
echo "  K50 指纹录入（$V 自动等手指 + 1107 自动恢复）"
echo "=================================================="
echo
echo "  怎么做：看到 \"PGWATCH: waiting for finger\" 就把手指"
echo "          平按在侧面电源键传感器上 1 秒，然后松开；"
echo "          等下一轮提示出现再按，重复约 16 次。"
echo
echo "  不用管抬手时机 —— 只有手指在传感器上时才会抓帧。"
echo "  中途若出现 1107，程序会自己先做便宜的 DAC 重载，"
echo "  不行再断电重启传感器，不需要你操作。"
echo
echo "  日志：$LOG"
echo "=================================================="
echo
read -r -p "准备好了按回车开始（Ctrl+C 取消）... " _ || true
echo
# FP_ITERS / FP_PG_TIMEOUT 只为自测留的口子（默认就是正常录入的参数）。
# 注意环境变量名是 PGW_TIMEOUT（ta_host 里 getenv("PGW_TIMEOUT")），
# 不是 PG_TIMEOUT —— 2026-10-31 实测两者混用，写错就等于没设。
env TA_PGWATCH=1 PGW_TIMEOUT=${FP_PG_TIMEOUT:-60} PGW_ENTER=136 TA_MIN_TPL=10 \
	TA_DAC_FROM_OTP=1 TA_LOG_LEVEL=3 GOODIXTA_QUIET=1 \
	"$HOST" "$TA" enroll "${FP_ITERS:-40}" 2>&1 | tee "$LOG"
rc=${PIPESTATUS[0]}
echo
echo "=== done rc=$rc ==="
echo "已生成的模板："
ls -l /var/lib/goodixta/finger_*.so 2>/dev/null || echo "  (没有 finger_*.so —— 按压次数不足或被跳过)"
read -n1 -r -p '按任意键关闭' _ || true
