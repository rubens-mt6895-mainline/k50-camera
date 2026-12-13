#!/bin/bash
# fake1107_test.sh [N] -- 在设备上跑 enroll 1 轮，用 FAKE_1107=N 让 TA 的 IRQ
# 循环假装返回 N 次 1107，从而在不需要手指的情况下走一遍 v169 恢复阶梯。
# PGW_AUTO=1 跳过等手指（测试钩子，只给自测用）。
set -u
N=${1:-2}
V=${V:-v173}
su k50 -s /bin/bash -c "cd /opt/goodixta && GOODIXTA_QUIET=1 TA_LOG_LEVEL=3 TA_PGWATCH=1 PGW_AUTO=1 FAKE_1107=$N TA_DAC_FROM_OTP=1 TA_MIN_TPL=16 timeout 600 ./bin/ta_host.$V ./ta/goodixfp.ta enroll 1 > /tmp/fake_$N.log 2>&1; echo exit=\$?"
echo "== ladder lines =="
grep -aE 'FAKE 1107|NEED_RESET|\[rec\]|dacdump|\[cap\]|heavy recovery|v169|SAVE final|\[enroll\] PGWATCH' "/tmp/fake_$N.log" | head -45
