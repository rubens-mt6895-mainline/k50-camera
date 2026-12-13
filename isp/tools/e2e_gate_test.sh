#!/bin/bash
# e2e_gate_test.sh -- 在设备上以 k50 身份跑「桌面入口那个脚本」本身（2 轮、6s 超时），
# 验证 image mode 之后整条链路仍然通。由 root 通过 ssh 'bash -s' 执行。
set -u
su k50 -s /bin/bash -c 'printf "\n\n" | FP_ITERS=2 FP_PG_TIMEOUT=6 bash /opt/goodixta/fp_enroll_gate.sh' > /tmp/e2e_gate.log 2>&1
echo "script exit=$?"
echo "== key lines =="
grep -aE 'PGWATCH|SAVE final|done rc|finger_|模板|FATAL|NEED_RESET' /tmp/e2e_gate.log | head -25
echo "== tail =="
tail -3 /tmp/e2e_gate.log
