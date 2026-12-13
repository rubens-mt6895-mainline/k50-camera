#!/bin/bash
# No-Enter attempt #4 -- the non-interactive auth path (the same one PAM uses).
#
# Why: every daemon variant of v88+/v91 processed ZERO frames
# (gf_irq_authenticate = 0) while the 10-01 proven host's daemon processed 82
# (with 85 dac errors from missing pacing).  The interactive path matched 2/8
# but needs an Enter per press.  The third path is `auth N` WITHOUT TA_PRESS:
# there the trustlet polls the sensor itself -- no Enter at all, which is
# exactly what a lock-screen unlock needs.  10-01 notes say this path grabbed
# empty frames when nobody was touching the sensor; with a finger actually
# tapping it should have a chance.
#
# Run as k50 (store is k50-owned; a root-run creates root:0600
# gf_calibration.so that later k50 sessions cannot read).
LOG=/home/k50/fp_nokey_run4.log
STORE=/var/lib/goodixta
H=/opt/goodixta/bin/ta_host          # 10-01 proven (matched 2/8 interactively)
V91=/home/k50/ta_host.v91            # paced v91 with TA_NO_MODE_FORCE/TA_NO_IRQ_SEED

: > "$LOG"; chmod 644 "$LOG"
cd /opt/goodixta || { echo "no /opt/goodixta"; exit 1; }

say()  { echo; echo "########## $* ##########"; echo; echo "########## $* ##########" >> "$LOG"; }
mark() { printf '[%s] MATCH=%s userid=%s CAPTURED=%s\n' "$1" \
	"$(grep -ac 'MATCH!' "$LOG")" "$(grep -ac 'get user id' "$LOG")" \
	"$(grep -ac 'CAPTURED' "$LOG")" | tee -a "$LOG"; }

# k50-owned cache; a root-owned 0600 gf_calibration.so from an earlier root run
# cannot be read by this session.
rm -f "$STORE/gf_calibration.so" "$STORE/gf_fdt_base.so" 2>/dev/null
echo "store cache cleared; owner check:" >> "$LOG"
ls -la "$STORE"/gf_calibration.so "$STORE"/gf_fdt_base.so >> "$LOG" 2>&1

say "P0 健康对照（交互式，2 次）：把手指放稳约 1 秒 -> 按回车；出现 'lift the finger FULLY' 后完全抬起 -> 再按回车"
# --foreground is mandatory: plain `timeout` puts the child in its own process
# group, so the first stdin read on the terminal earns a SIGTTIN and the host
# freezes in state T forever (observed 00:10, pid 11944 PGID 11943 TPGID 11938).
TA_PRESS=1 GOODIXTA_QUIET=1 TA_LOG_LEVEL=3 timeout --foreground 120 $H ta/goodixfp.ta auth 2 >> "$LOG" 2>&1
mark P0-interactive-proven

say "P1 免回车（proven 主机，非交互 auth 6）：从现在起请【轻按 -> 停约 1 秒 -> 完全抬起 -> 停 2 秒】，反复做，直到提示下面一段"
FP_VERIFY=1 GOODIXTA_QUIET=1 TA_LOG_LEVEL=3 timeout --foreground 90 $H ta/goodixfp.ta auth 6 >> "$LOG" 2>&1
mark P1-proven-noninteractive

say "P2 免回车（v91 主机，非交互 auth 6）：继续同样节奏【轻按 -> 停 1 秒 -> 抬起 -> 停 2 秒】"
FP_VERIFY=1 GOODIXTA_QUIET=1 TA_LOG_LEVEL=3 timeout --foreground 90 $V91 ta/goodixfp.ta auth 6 >> "$LOG" 2>&1
mark P2-v91-noninteractive

say "P3 免回车（v91 + 不播种模式/事件位）：继续同样节奏"
FP_VERIFY=1 TA_NO_MODE_FORCE=1 TA_NO_IRQ_SEED=1 GOODIXTA_QUIET=1 TA_LOG_LEVEL=3 timeout --foreground 90 $V91 ta/goodixfp.ta auth 6 >> "$LOG" 2>&1
mark P3-v91-noseed

say "全部结束 —— 请把这行发给我"
{
	echo "###### RUN4 RESULT: $(mark P0 2>/dev/null | tr -d '\n') ######"
	grep -a -e 'P0-' -e 'P1-' -e 'P2-' -e 'P3-' "$LOG" | tail -8
	echo "--- 图像质量证据 ---"
	grep -a -e 'image_quality' -e 'valid_area' -e 'gf_cali_preprocess' -e 'gf_irq_authenticate' "$LOG" | head -10
} | tee -a "$LOG"
