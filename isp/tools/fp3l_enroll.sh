#!/bin/bash
# fp3l_enroll.sh — 一次 Goodix 录入会话的【三层日志】统一采集
#
#   层1 TEE  : ta_host 自带的 ut_pf_log_msg -> stderr（[ta/N] 行）+ TA 日志环 dump
#              （含 gf_TemplatesASP25DGetFeature ret=%d、asp_tplnum、g_fpTemplateNum）
#   层2 REE  : ta_host 就是 CA，它的 [host]/[spi#]/[cfg#] 行 -> stderr（与层1同一股）
#   层3 KMSG : 内核 /dev/kmsg（goodix_fp / SPI / IRQ136 / teei），单独抓
#
# 用法（设备上，root）：
#   tools/fp3l_enroll.sh [rounds] [min_tpl]
# 环境可覆盖：
#   TA_HOST_BUILD=./bin/ta_host.v200   用哪个 host（默认 v200，带 ASP 观测桩）
#   CUES=1                            按压/抬起语音提示（默认 1；CI/无人值守设 0）
#   OUT=/opt/goodixta/logs             输出根目录
#
# 输出目录：$OUT/fp3l_<时间戳>/
#   ta.log     层1+层2（TEE + REE，stderr 合并）
#   kmsg.log   层3（内核，带墙钟前缀便于对齐）
#   summary.txt  ASP/模板推进 + TEE 报错 + 内核 goodix 行的摘要
#
# ⚠️ 本脚本会驱动真实录入，需要用户按压传感器。按压前先征得用户同意（硬规矩）。
set -u

N=${1:-10}
MINTPL=${2:-10}
BUILD=${TA_HOST_BUILD:-./bin/ta_host.v200}
CUES=${CUES:-1}
OUTROOT=${OUT:-/opt/goodixta/logs}

cd /opt/goodixta || { echo "no /opt/goodixta"; exit 1; }
TS=$(date +%Y%m%d-%H%M%S)
OUT="$OUTROOT/fp3l_$TS"
mkdir -p "$OUT" || exit 1
TA_LOG="$OUT/ta.log"
KMSG_LOG="$OUT/kmsg.log"

echo "=== fp3l enroll start $TS build=$BUILD rounds=$N min_tpl=$MINTPL cues=$CUES ==="
echo "=== out: $OUT ==="

cue() {
	[ "$CUES" = "1" ] || return 0
	[ -f "/opt/goodixta/cues/$1.wav" ] || return 0
	runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 wpctl set-mute @DEFAULT_AUDIO_SINK@ 0 >/dev/null 2>&1
	runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 wpctl set-volume @DEFAULT_AUDIO_SINK@ 0.40 >/dev/null 2>&1
	runuser -u k50 -- env XDG_RUNTIME_DIR=/run/user/1000 pw-play "/opt/goodixta/cues/$1.wav" >/dev/null 2>&1
}

# ---- 层3：内核 kmsg 后台跟随（每行加墙钟前缀，便于和 ta.log 对齐）----
: > "$KMSG_LOG"
echo "=== kmsg capture start $TS (wall-clock prefixed) ===" >> "$KMSG_LOG"
( exec > "$KMSG_LOG" 2>&1
  # /dev/kmsg 读到的是 "pri,seq,ts,flag;message"；只取 message，前面打墙钟
  while IFS= read -r line; do
    printf '%s %s\n' "$(date +%H:%M:%S.%3N)" "${line#*;}"
  done < /dev/kmsg
) &
KPID=$!
# 给 kmsg 一个起跑窗口
sleep 1

# ---- 语音提示监看（按压/抬起/完成）----
WATCH=""
if [ "$CUES" = "1" ]; then
	( tail -n0 -F "$TA_LOG" 2>/dev/null | while read -r line; do
		case "$line" in
			*"=== press finger"*) cue press ;;
			*"PGWATCH: pressed"*|*"PGWATCH: ok"*|*"PGWATCH: got"*) cue lift ;;
			*"POST_ENROLL"*|*"SAVE"*|*"template saved"*|*"done:"*) cue done ;;
		esac
	done ) &
	WATCH=$!
fi

# ---- 层1+层2：ta_host enroll（TEE + REE 全走 stderr）----
#   TA_TPLNUM=1  打开 ASP 观测行（asp_tplnum/score0），不影响模板数
#   TA_LOG_LEVEL=5  TEE 最详细（含 gf_TemplatesASP25DGetFeature ret=%d）
timeout 3600 env TA_LOG_LEVEL=5 TA_TPLNUM=1 TA_MIN_TPL="$MINTPL" \
	GOODIXTA_PRESENCE=chip TA_PGWATCH=1 PGW_ENTER=136 PGW_TIMEOUT=180 \
	"$BUILD" ./ta/goodixfp.ta enroll "$N" > "$TA_LOG" 2>&1
RC=$?

# 收尾
[ -n "$WATCH" ] && { kill "$WATCH" 2>/dev/null; pkill -P "$WATCH" 2>/dev/null; }
kill "$KPID" 2>/dev/null
sleep 0.5
echo "=== fp3l enroll end rc=$RC $(date +%T) ===" >> "$TA_LOG"

# ---- summary：ASP/模板推进 + TEE 报错 + 内核 goodix 行 ----
{
	echo "### fp3l $TS  rc=$RC  ta.log=$(wc -l < "$TA_LOG")L  kmsg=$(wc -l < "$KMSG_LOG")L"
	echo
	echo "### [ASP/模板推进]（层1 TEE）—— n 应随每次 ENROLL 递增，score0 应非 0"
	grep -aE "asp_tplnum|g_fpTemplateNum|TemplatesASP25DGetFeature|tplcheck|template saved|score0|\bscore\b|SAVE|POST_ENROLL" "$TA_LOG" | tail -80
	echo
	echo "### [TEE 报错]"
	grep -aE "\[E\]|errno=|GF_ERROR|1107|ret=-|BAD_PARAMS|status=[1-9]" "$TA_LOG" | tail -40
	echo
	echo "### [内核 goodix/spi/irq]（层3）"
	grep -aiE "goodix|gf_|spi|teei|irq|136|teec|ut pf" "$KMSG_LOG" | tail -40
} > "$OUT/summary.txt" 2>&1

chown -R k50:k50 "$OUT" 2>/dev/null
echo "captured -> $OUT  (rc=$RC)"
echo "  看摘要:  sed -n '1,200p' $OUT/summary.txt"
echo "  全 TEE:  less $OUT/ta.log"
echo "  全内核:  less $OUT/kmsg.log"
exit $RC
