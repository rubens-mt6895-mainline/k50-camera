#!/bin/bash
# fp_auth_interactive.sh -- 交互式指纹验证（TA_PRESS 节奏，与 10-01 唯一成功那次一致）
#
# 背景：FP_VERIFY 非交互模式（run_verify_long.sh）里主机每 150ms 灌一次 IRQ，
# 传感器被连打 -> 大量 TOO_FAST(1094) 与无效帧，24 次按压里算法虽然出现
# 4 次 "authenticate success, finger_id=1"，却始终没有走到 gf_ta_get_user_id。
# 10-01 成功那次用的是 TA_PRESS 的"放手指->回车"人工节奏（fp_auth_v73b2.txt）。
cd /opt/goodixta || exit 1
LOG=/home/k50/fp_auth_interactive_$(date +%H%M%S).txt
cat <<'EOF'
============================================================
  指纹验证（人工节奏 / TA_PRESS）
  每次重复下面两步：
   1) 看到 "put the ENROLLED finger on the sensor, then press Enter"
      -> 先把手指按在屏幕下方传感器上并**按住**，再按回车
   2) 看到 "lift the finger FULLY, then press Enter"
      -> 抬起手指，再按回车
  共 8 次；出现 MATCH! 就算成功。
============================================================
EOF
sudo TA_PRESS=1 GOODIXTA_QUIET=1 TA_LOG_LEVEL=4 \
	./bin/ta_host ta/goodixfp.ta auth 8 2>&1 | tee "$LOG"
rc=${PIPESTATUS[0]}
echo "###### RESULT: exit=$rc ######"
grep -a "MATCH! finger\|get user id" "$LOG" | head -5
echo "[窗口保留] 日志：$LOG"
sleep 3600
