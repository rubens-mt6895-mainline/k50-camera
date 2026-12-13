#!/bin/bash
# fp_session_oldhost.sh -- one guided session, run on the phone's own screen.
#
# Context: /opt/goodixta/bin/ta_host has been swapped to the 2026-10-01
# proven-MATCH loader (md5 d723e2269b201ba9fa8b32fdac2da483, "fingerlist_find_by_id
# restored", NO "sizeof_finger_template NOP").  The v86b host that failed every
# press applied that extra NOP, and the template it saved is 55172 bytes while the
# proven one was 57719 bytes -- so either the old host alone fixes delivery, or the
# stored template must be re-enrolled with it.
#
# Step 1 tests the existing template.  Only if it does not match does the script
# re-enroll with the old host, re-sync the store and verify again.
#
# Usage: konsole window as k50 -> /home/k50/fp_session_oldhost.sh
cd /opt/goodixta || exit 1
STAMP=$(date +%H%M%S)

say() { echo; echo "============================================================"; echo "== $*"; echo "============================================================"; echo; }
report() {
	echo "--- $1 ---"
	echo "MATCH      : $(grep -a -c 'MATCH! finger' "$1")"
	echo "get_user_id: $(grep -a -c 'get user id' "$1")"
	grep -a 'get user id' "$1" | head -3
	grep -a '\[auth\] done' "$1" | tail -1
	grep -a 'SAVE final status' "$1" | tail -1
}

say "指纹会话（10-01 proven 主机：无 v66 sizeof NOP）  $STAMP"
echo "本窗口会自动跑 4 步，全程请看窗口提示："
echo "  步骤1 用现有模板验证 8 次（若命中就结束）"
echo "  步骤2 若不中 → 重新录入约 30 次（这是最关键的一步）"
echo "  步骤3 同步模板槽位（自动）"
echo "  步骤4 再验证 8 次"
echo "节奏：窗口出现 press 提示后再把手指放上传感器，停稳约 1 秒，抬起，按回车。"
echo "（手指放上去才按回车；不要空按。）"
echo "开始前请确认：手指干燥、传感器干净、屏幕亮着。"
echo "按回车开始步骤 1 ..."
read -r _

# ---------------- 步骤 1 ----------------
say "步骤 1/4：用现有模板验证（8 次按压）  $STAMP"
LOG1=/home/k50/fp_sess1_verify_$STAMP.txt
TA_PRESS=1 GOODIXTA_QUIET=1 TA_LOG_LEVEL=3 ./bin/ta_host ta/goodixfp.ta auth 8 2>&1 | tee "$LOG1"
M1=$(grep -a -c 'MATCH! finger' "$LOG1")
D1=$(grep -a -c 'get user id' "$LOG1")
say "步骤 1 结果：MATCH=$M1  get_user_id=$D1   日志=$LOG1"
report "$LOG1"
if [ "$M1" -gt 0 ] || [ "$D1" -gt 0 ]; then
	say "★ 命中！现有模板 + 旧主机就能匹配，不需要重新录入。"
	echo "###### SESSION RESULT: MATCH_FIRST_TRY MATCH=$M1 USERID=$D1 ######"
	echo "请把这一行告诉 Claude，窗口保持打开。"
	sleep 3600; exit 0
fi

# ---------------- 步骤 2 ----------------
say "步骤 2/4：重新录入（约 30 次按压，用旧主机）  $STAMP"
echo "窗口会提示 press finger (n/30)，每次都要：手指放上 → 停稳 → 抬起 → 回车。"
TA_PRESS=1 TA_MIN_TPL=10 TA_LOG_LEVEL=3 GOODIXTA_QUIET=1 ./bin/ta_host ta/goodixfp.ta enroll 30 2>&1 | tee /home/k50/fp_sess2_enroll_$STAMP.txt
LOG2=/home/k50/fp_sess2_enroll_$STAMP.txt
say "步骤 2 结果：$(grep -a 'SAVE final status' "$LOG2" | tail -1)"
ls -l /var/lib/goodixta/finger_0_0.so 2>/dev/null
echo "ladder:"; grep -a 'tplcheck' "$LOG2" | tail -12

# ---------------- 步骤 3 ----------------
say "步骤 3/4：同步模板槽位 + ASP fid（goodix-fp-syncslots）"
sudo /usr/local/bin/goodix-fp-syncslots

# ---------------- 步骤 4 ----------------
say "步骤 4/4：再验证 8 次  $STAMP"
LOG4=/home/k50/fp_sess4_verify_$STAMP.txt
TA_PRESS=1 GOODIXTA_QUIET=1 TA_LOG_LEVEL=3 ./bin/ta_host ta/goodixfp.ta auth 8 2>&1 | tee "$LOG4"
M4=$(grep -a -c 'MATCH! finger' "$LOG4")
D4=$(grep -a -c 'get user id' "$LOG4")
say "步骤 4 结果：MATCH=$M4  get_user_id=$D4   日志=$LOG4"
report "$LOG4"
echo "###### SESSION RESULT: AFTER_REENROLL MATCH=$M4 USERID=$D4 ######"
echo "请把这一行告诉 Claude，窗口保持打开。"
sleep 3600
