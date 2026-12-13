#!/bin/bash
# fp_enroll_gui.sh — 在 K50 本机屏幕上做「交互式（TA_PRESS）」真实指纹录入
#
# 为什么必须交互：非交互流程靠 WAIT_FINGER/IRQ 边沿驱动，而本机 GPIO136 浮空会
# 被 ~50Hz 环境噪音触发，于是主机在「手指并不在传感器上」的时刻抓帧 —— 抓到的
# 空帧 image_quality=0 / valid_area=0，算法永不 stitching（g_fpTemplateNum 恒 0），
# 录入永远"跑满次数但出不了模板"。TA_PRESS=1 把抓帧时机交给操作者确认（手指压好
# 后再按回车），这是 2026-10-01 唯一成功出模板并 MATCH 的流程。
#
# 配置与 10-01 成功那次完全一致: TA_PRESS=1, TA_MIN_TPL=10 (enrolling_min_templates
# 26->10), enroll 30 (10 次左右有效按压即可完成, 留足余量).
cd /opt/goodixta || { echo "找不到 /opt/goodixta"; sleep 60; exit 1; }

LOG="/home/k50/fp_enroll_gui_$(date +%H%M%S).txt"
echo "=============================================="
echo "  交互式指纹录入（TA_PRESS）"
echo "  配置: TA_PRESS=1  TA_MIN_TPL=10  enroll 30"
echo "  日志: $LOG"
echo "=============================================="
echo
echo "  按提示做: 手指平放在传感器上 -> 按回车 -> 抬起手指 -> 再来一次"
echo

export TA_PRESS=1
export TA_MIN_TPL=10
export TA_LOG_LEVEL=3
export GOODIXTA_QUIET=1

./bin/ta_host ta/goodixfp.ta enroll 30 2>&1 | tee -a "$LOG"
rc=${PIPESTATUS[0]}
echo
echo "============== ta_host 退出 rc=$rc =============="
echo "模板文件:"
ls -l /var/lib/goodixta/finger_*.so 2>/dev/null || echo "  （没有 finger_*.so —— 这次没出模板）"
echo
echo "重跑就在这个窗口里执行:  cd /opt/goodixta && /home/k50/fp_enroll_gui.sh"
echo "（窗口保持打开 60 分钟）"
sleep 3600
