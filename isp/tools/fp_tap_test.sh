#!/bin/bash
# K50 fingerprint "no-Enter" rhythm test.
#
# The pam helper feeds the trustlet's Enter prompts itself, so the operator
# only has to touch the sensor.  Everything is paced like the human rhythm
# that has actually matched on this device (settle ~2s, cycle ~1.5-2.5s).
export FP_PAM_SINGLE=0
export FP_PAM_PRESSES=14
export FP_PAM_BUDGET=80
export FP_PAM_FIRST_SETTLE=2.0
export FP_PAM_SETTLE=2.5
export FP_PAM_PROBE_SETTLE=2.0
export FP_PAM_PROBE_CYCLE=1.5
export FP_PAM_CYCLE=1.5
# never bail early: keep the paced captures running for the whole budget
export FP_PAM_ABSENT_PRESSES=999
export FP_PAM_VERBOSE=1
export FP_PAM_LOG=/home/k50/fp_tap_test.log
export FP_PAM_TAIL=/home/k50/fp_tap_test.tail
export FP_PAM_STATE=/home/k50/fp_tap_test.state
export FP_PAM_LOCK=/home/k50/fp_tap_test.lock
export PAM_USER=k50

clear
echo "==========================================================="
echo "  K50 指纹测试：不用按回车，只碰传感器"
echo ""
echo "  把手指放到机身侧边的指纹传感器上，按这个节奏重复："
echo "      按住约 2 秒  →  抬起约 1 秒  →  再按住 ……"
echo "  持续大约 45 秒（下面会实时显示每次采集的结果）"
echo ""
echo "  不用输入密码，也不用按回车键。"
echo "==========================================================="
echo
/usr/local/bin/goodix-fp-pam
rc=$?
echo
echo "===== 结束 rc=$rc ====="
tailn=/home/k50/fp_tap_test.tail
if [ -f "$tailn" ]; then
    printf '真实指纹帧 (status=0/1064): %s\n' "$(grep -cE 'final status=(0|1064)( |$)' "$tailn")"
    printf '空帧/太快 (status=1094)   : %s\n' "$(grep -c 'final status=1094' "$tailn")"
    printf '命中 (MATCH)             : %s\n' "$(grep -c 'MATCH! finger recognised' "$tailn")"
    printf '完整按压次数             : %s\n' "$(grep -c 'lift the finger FULLY' "$tailn")"
fi
echo
echo "看完按回车关闭此窗口"
read x
