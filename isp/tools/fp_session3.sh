#!/bin/bash
# fp_session3.sh -- guided session, fixed: the store backup dir must be k50-writable.
#
# BUG in fp_session2.sh: clean_store() moved the slot files into /root/... but the
# window runs as k50 and /root is drwx------ root, so mkdir+mv both failed silently
# (their stderr was sent to /dev/null).  The store therefore still had its 5 slots,
# the TA answered gf_fingerlist_is_enroll_allowed "up to the limit, used_count:5,
# max_count:5" -> GF_ERROR_REACH_FINGERS_UPLIMIT (errno 1005) on every press, and
# g_fpTemplateNum stayed 4294967295 (-1) for both Stage A and Stage D.
# The backups go to /home/k50/fp_store_* now, and the script aborts if the store
# is not actually empty.
#
# Stage A  clean -> enroll 20 @ min_templates=10 -> syncslots -> verify 8
# Stage D  only if Stage A/C failed: clean -> enroll 60 @ min_templates=26
#          -> syncslots -> verify 8
cd /opt/goodixta || exit 1
STAMP=$(date +%H%M%S)
STORE=/var/lib/goodixta
BK=/home/k50/fp_store_$STAMP

say() { echo; echo "============================================================"; echo "== $*"; echo "============================================================"; echo; }
report() {
	echo "--- $1 ---"
	echo "MATCH      : $(grep -a -c 'MATCH! finger' "$1")"
	echo "get_user_id: $(grep -a -c 'get user id' "$1")"
	grep -a 'get user id' "$1" | head -3
	grep -a '\[auth\] done' "$1" | tail -1
}
clean_store() {
	local dst="$1"
	mkdir -p "$dst" || { echo "!! 无法创建 $dst"; return 1; }
	mv -f "$STORE"/finger_0_*.so "$dst"/ || { echo "!! 移动槽位文件失败"; return 1; }
	local n
	n=$(ls "$STORE"/finger_0_*.so 2>/dev/null | wc -l)
	if [ "$n" != "0" ]; then echo "!! 槽位没有清干净，还剩 $n 个"; return 1; fi
	echo "OK: 槽位已清空（旧文件在 $dst）"
	ls -l "$dst" | head -12
	return 0
}

say "指纹会话 3（修正版：先真正清空槽位，再重新录入）  $STAMP"
echo "上一版脚本的备份目录写到了 /root（k50 没权限），所以槽位根本没被清空，"
echo "TA 认为已经录满 5 个手指，把每一帧都退回了 errno=1005 —— 本次已修好并会自检。"
echo
echo "★ 按压节奏（上次有 13 次因太快被判 TOO_FAST）："
echo "   1) 看到 put ... finger on the sensor, then press Enter"
echo "      → 先把手指平放压在传感器上，停稳约 1 秒，再按回车。"
echo "   2) 保持手指不动，等窗口出现 lift finger FULLY, then press Enter"
echo "      → 这时才抬手指，停一下，按回车进入下一次。"
echo "   3) 不要提前抬手指，不要在手指没放上去时按回车。"
echo "按回车开始 ..."
read -r _

# ---------------- Stage A ----------------
say "Stage A：清空槽位 → 重新录入（TA_MIN_TPL=10，最多 20 次）"
clean_store "$BK" || { echo "清空失败，终止。"; sleep 3600; exit 1; }
LOGA=/home/k50/fp_sessA2_enroll10_$STAMP.txt
TA_PRESS=1 TA_MIN_TPL=10 TA_LOG_LEVEL=3 GOODIXTA_QUIET=1 ./bin/ta_host ta/goodixfp.ta enroll 20 2>&1 | tee "$LOGA"
say "Stage A 结束：$(grep -a 'SAVE final status' "$LOGA" | tail -1)"
echo "--- 采样阶梯 ---"; grep -a 'tplcheck' "$LOGA" | tail -14
echo "--- 是否有 1005（录满被拒） ---"; grep -a -c "REACH_FINGERS_UPLIMIT" "$LOGA"
SZ=$(stat -c %s "$STORE"/finger_0_0.so 2>/dev/null)
echo ">>> Stage A 模板尺寸 = ${SZ:-none} 字节（10-01 proven 的 10 样本模板是 57719）"

# ---------------- Stage B ----------------
say "Stage B：同步槽位（goodix-fp-syncslots）"
/usr/local/bin/goodix-fp-syncslots

# ---------------- Stage C ----------------
say "Stage C：验证 8 次"
LOGC=/home/k50/fp_sessC2_verify_$STAMP.txt
TA_PRESS=1 GOODIXTA_QUIET=1 TA_LOG_LEVEL=3 ./bin/ta_host ta/goodixfp.ta auth 8 2>&1 | tee "$LOGC"
MA=$(grep -a -c 'MATCH! finger' "$LOGC"); DA=$(grep -a -c 'get user id' "$LOGC")
say "Stage C 结果：MATCH=$MA  get_user_id=$DA"
report "$LOGC"
if [ "$MA" -gt 0 ] || [ "$DA" -gt 0 ]; then
	echo "###### SESSION3 RESULT: STAGE_A MATCH=$MA USERID=$DA SIZE=${SZ:-?} ######"
	echo "★ 命中！请把上面这行告诉 Claude，窗口保持打开。"
	sleep 3600; exit 0
fi

# ---------------- Stage D ----------------
say "Stage D：用原生 26 样本重新录入（更厚的模板，最多 60 次按压）"
echo "这次要按很多次（目标 26 个合格样本，通常 30~45 次）。节奏同上。"
clean_store "$BK/before_D" || { echo "清空失败，终止。"; sleep 3600; exit 1; }
LOGD=/home/k50/fp_sessD2_enroll26_$STAMP.txt
TA_PRESS=1 TA_MIN_TPL=26 TA_LOG_LEVEL=3 GOODIXTA_QUIET=1 ./bin/ta_host ta/goodixfp.ta enroll 60 2>&1 | tee "$LOGD"
say "Stage D 录入结束：$(grep -a 'SAVE final status' "$LOGD" | tail -1)"
echo "--- 采样阶梯 ---"; grep -a 'tplcheck' "$LOGD" | tail -20
echo "--- 是否有 1005 ---"; grep -a -c "REACH_FINGERS_UPLIMIT" "$LOGD"
SZ2=$(stat -c %s "$STORE"/finger_0_0.so 2>/dev/null)
echo ">>> Stage D 模板尺寸 = ${SZ2:-none} 字节（参考：24 样本≈265753）"
say "Stage D：同步槽位"
/usr/local/bin/goodix-fp-syncslots
say "Stage D：验证 8 次"
LOGE=/home/k50/fp_sessE2_verify_$STAMP.txt
TA_PRESS=1 GOODIXTA_QUIET=1 TA_LOG_LEVEL=3 ./bin/ta_host ta/goodixfp.ta auth 8 2>&1 | tee "$LOGE"
MB=$(grep -a -c 'MATCH! finger' "$LOGE"); DB=$(grep -a -c 'get user id' "$LOGE")
say "Stage D 验证结果：MATCH=$MB  get_user_id=$DB"
report "$LOGE"
echo "###### SESSION3 RESULT: STAGE_D MATCH=$MB USERID=$DB SIZE=${SZ2:-?} (stageA=${SZ:-?}) ######"
echo "请把上面这行告诉 Claude，窗口保持打开。"
sleep 3600
