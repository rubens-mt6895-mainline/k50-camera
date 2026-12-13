#!/bin/bash
# fp_session2.sh -- second guided session (old proven host, clean-store re-enrollment).
#
# Findings that drive this script (2026-10-06 23:0x):
#  * The first session's re-enrollment was REFUSED by the TA:
#      [gf_fingerlist_is_enroll_allowed] up to the limit, used_count:5, max_count:5
#      exit. err=GF_ERROR_REACH_FINGERS_UPLIMIT, errno=1005
#    because goodix-fp-syncslots had replicated slot 0 into slots 1..4, and the TA
#    counts every populated slot as a finger (max_fingers_per_user=5).  All 30 presses
#    therefore did nothing (g_fpTemplateNum=4294967295 on every line).
#    => a re-enrollment must start from a store with NO finger_0_*.so at all.
#  * The stored template was NOT damaged by that run (md5 e0845e0d... == the 22:31 backup).
#  * The template in the store was enrolled by the v86b host (with the extra
#    sizeof_finger_template NOP) and is 55172 bytes, while the 10-01 proven-MATCH
#    enrollment was 57719 bytes for the same 10-sample setting.
#    Stage A re-enrolls with the old proven host to see which size this host produces.
#
# Stage A  clean store -> enroll 20 presses @ min_templates=10  (12 presses usually suffice)
# Stage B  syncslots
# Stage C  verify 8 presses  -> if it delivers (get user id / MATCH) we are done
# Stage D  only if Stage C failed: clean store -> enroll 60 @ min_templates=26 (native,
#          gives the full-size ~265 KB template) -> syncslots -> verify 8
cd /opt/goodixta || exit 1
STAMP=$(date +%H%M%S)
STORE=/var/lib/goodixta

say() { echo; echo "============================================================"; echo "== $*"; echo "============================================================"; echo; }
report() {
	echo "--- $1 ---"
	echo "MATCH      : $(grep -a -c 'MATCH! finger' "$1")"
	echo "get_user_id: $(grep -a -c 'get user id' "$1")"
	grep -a 'get user id' "$1" | head -3
	grep -a '\[auth\] done' "$1" | tail -1
}
clean_store() {
	mkdir -p "$1"
	mv -f "$STORE"/finger_0_*.so "$1"/ 2>/dev/null
	echo "store cleaned; moved finger_0_*.so -> $1"
	ls -l "$STORE" | head -12
}

say "指纹会话 2（10-01 proven 主机 + 干净存储重新录入）  $STAMP"
echo "为什么上次第 2 步没采到东西：我做的槽位复制把 5 个槽位全占了，TA 认为已经录满 5 个手指，"
echo "直接拒绝录入（errno=1005）。这次先把槽位清空再录。"
echo
echo "★ 按压节奏（很重要，上次 13 次被判 TOO_FAST=太快）："
echo "   1) 看到  put ... finger on the sensor, then press Enter"
echo "      → 先把手指平放压在传感器上，停稳约 1 秒，再按回车。"
echo "   2) 保持手指不动，等窗口出现  lift finger FULLY, then press Enter"
echo "      → 这时才抬起手指，停一下，按回车，进入下一次。"
echo "   3) 不要提前抬手指；不要在手指没放上去时按回车。"
echo "按回车开始 ..."
read -r _

# ---------------- Stage A ----------------
say "Stage A：清空槽位后用旧主机重新录入（TA_MIN_TPL=10，最多 20 次）  $STAMP"
clean_store /root/fp_store_before_A_$STAMP
LOGA=/home/k50/fp_sessA_enroll10_$STAMP.txt
TA_PRESS=1 TA_MIN_TPL=10 TA_LOG_LEVEL=3 GOODIXTA_QUIET=1 ./bin/ta_host ta/goodixfp.ta enroll 20 2>&1 | tee "$LOGA"
say "Stage A 结束：$(grep -a 'SAVE final status' "$LOGA" | tail -1)"
echo "--- 采样阶梯 ---"; grep -a 'tplcheck' "$LOGA" | tail -14
echo "--- 产物 ---"; ls -l "$STORE"/finger_0_0.so 2>/dev/null
SZ=$(stat -c %s "$STORE"/finger_0_0.so 2>/dev/null)
echo ">>> Stage A 模板尺寸 = ${SZ:-none} 字节（10-01 proven 的 10 样本模板是 57719）"

# ---------------- Stage B ----------------
say "Stage B：同步槽位（goodix-fp-syncslots）"
/usr/local/bin/goodix-fp-syncslots

# ---------------- Stage C ----------------
say "Stage C：验证 8 次  $STAMP"
LOGC=/home/k50/fp_sessC_verify_$STAMP.txt
TA_PRESS=1 GOODIXTA_QUIET=1 TA_LOG_LEVEL=3 ./bin/ta_host ta/goodixfp.ta auth 8 2>&1 | tee "$LOGC"
MA=$(grep -a -c 'MATCH! finger' "$LOGC"); DA=$(grep -a -c 'get user id' "$LOGC")
say "Stage C 结果：MATCH=$MA  get_user_id=$DA   日志=$LOGC"
report "$LOGC"
if [ "$MA" -gt 0 ] || [ "$DA" -gt 0 ]; then
	echo "###### SESSION2 RESULT: STAGE_A_ENROLL10 MATCH=$MA USERID=$DA SIZE=${SZ:-?} ######"
	echo "★ 命中！请把上面这行告诉 Claude，窗口保持打开。"
	sleep 3600; exit 0
fi

# ---------------- Stage D ----------------
say "Stage D：再用原生 26 样本重新录入（更厚的模板；最多 60 次按压）  $STAMP"
echo "这一次需要按很多次（目标 26 个合格样本，可能要 30~45 次）。节奏同上：先放手指→停 1 秒→回车；"
echo "看到 lift 提示才抬手指→回车。"
clean_store /root/fp_store_before_D_$STAMP
LOGD=/home/k50/fp_sessD_enroll26_$STAMP.txt
TA_PRESS=1 TA_MIN_TPL=26 TA_LOG_LEVEL=3 GOODIXTA_QUIET=1 ./bin/ta_host ta/goodixfp.ta enroll 60 2>&1 | tee "$LOGD"
say "Stage D 录入结束：$(grep -a 'SAVE final status' "$LOGD" | tail -1)"
echo "--- 采样阶梯 ---"; grep -a 'tplcheck' "$LOGD" | tail -20
echo "--- 产物 ---"; ls -l "$STORE"/finger_0_0.so 2>/dev/null
SZ2=$(stat -c %s "$STORE"/finger_0_0.so 2>/dev/null)
echo ">>> Stage D 模板尺寸 = ${SZ2:-none} 字节（参考：24 样本≈265753）"
say "Stage D：同步槽位"
/usr/local/bin/goodix-fp-syncslots
say "Stage D：验证 8 次"
LOGE=/home/k50/fp_sessE_verify_$STAMP.txt
TA_PRESS=1 GOODIXTA_QUIET=1 TA_LOG_LEVEL=3 ./bin/ta_host ta/goodixfp.ta auth 8 2>&1 | tee "$LOGE"
MB=$(grep -a -c 'MATCH! finger' "$LOGE"); DB=$(grep -a -c 'get user id' "$LOGE")
say "Stage D 验证结果：MATCH=$MB  get_user_id=$DB   日志=$LOGE"
report "$LOGE"
echo "###### SESSION2 RESULT: STAGE_D_ENROLL26 MATCH=$MB USERID=$DB SIZE=${SZ2:-?} (stageA_size=${SZ:-?}) ######"
echo "请把上面这行告诉 Claude，窗口保持打开。"
sleep 3600
