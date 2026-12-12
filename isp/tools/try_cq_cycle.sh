#!/bin/bash
# 帧率实验：开启 p_cq_cycle 跑一次，报告结果，然后恢复配置
#
# 背景：管线实际上只跑一份 CQ，硬件因此反复写同一个缓冲，其余 7 个保持
# "unwritten"，交付率被钉在 30/8 ≈ 3.75 fps（实测 4.00）。p_cq_cycle 的做法是
# 把 compose 已经产出过的 CQ（各自指向不同缓冲）记下来，在每个 SOF 轮转重发，
# 不修改任何 CQ 字节。
#
# 用法（在主机上）：
#   ./tools/try_cq_cycle.sh            # 120 帧
#   ./tools/try_cq_cycle.sh 60
#
# 判据见输出末尾的 CQRING 行：
#   n=1  -> compose 只产出过一份 CQ，轮转没发生（先解决 compose 频率）
#   n>1  -> 轮转发生了，再看交付率是否超过 4.00 fps
#
# 脚本结束时会自动把 p_cq_cycle 从 onebutton.sh 里去掉（生产配置应保持关闭）。

set -u
N="${1:-120}"
OB=/root/onebutton.sh

echo "== 1/8 记录原始配置 =="
ORIG=$(ssh k50 "grep -c 'p_cq_cycle' $OB" 2>/dev/null || echo "?")
echo "原始 onebutton 里 p_cq_cycle 出现次数: $ORIG"

echo "== 2/8 确认 camsys 模块含 p_cq_cycle =="
# 注意：不能查 /sys/module/.../parameters/ —— 那时模块可能还没加载，
# ls 失败就会被误判成"没有该参数"。直接比对 .ko 的 md5 更可靠。
HAS=$(ssh k50 'md5sum /root/pkg/mods/mtk-cam-isp.ko 2>/dev/null | cut -c1-8' 2>/dev/null)
if [ "${HAS:-}" != "1f0c3cb3" ]; then
	echo "错误：设备上的 mtk-cam-isp.ko md5=${HAS:-取不到}，预期 1f0c3cb3。" >&2
	echo "      该构建才含 p_cq_cycle；旧构建里这个参数不存在。" >&2
	echo "      先把带该参数的 ko 部署上去再跑本脚本，否则参数会被静默忽略、结果无意义：" >&2
	echo "      scp out/isp_port/mtk-cam-isp.ko k50:/root/pkg/mods/mtk-cam-isp.ko.new \\" >&2
	echo "        && ssh k50 'mv /root/pkg/mods/mtk-cam-isp.ko.new /root/pkg/mods/mtk-cam-isp.ko'" >&2
	exit 1
fi
echo "模块带 p_cq_cycle，可以继续"

echo "== 3/8 确认传感器模块是 30 fps 版 =="
# 旧的 15 fps 版本（frame_length_def=7316）会把整条链路的帧率上限压到 15，
# 那样测出来的任何数字都不反映 camsys 侧的问题。
SEN_OK=$(ssh k50 'md5sum /root/pkg/mods/imx582.ko 2>/dev/null | cut -c1-8' 2>/dev/null)
if [ "${SEN_OK:-}" != "01abb818" ]; then
	echo "!! 传感器模块 md5=${SEN_OK:-取不到}，预期 01abb818（30 fps 版）。" >&2
	echo "!! 若跑的是旧版，帧率会被压到 15 fps，本次测量无意义：" >&2
	echo "   scp out/sens/imx582.ko k50:/root/pkg/mods/imx582.ko.new \\" >&2
	echo "     && ssh k50 'mv /root/pkg/mods/imx582.ko.new /root/pkg/mods/imx582.ko'" >&2
	exit 1
fi
echo "传感器模块为 30 fps 版"

echo "== 4/8 干净重启（残留状态会让 bringup 失败）=="
ssh k50 'sync; echo 1 > /proc/sys/kernel/sysrq; echo b > /proc/sysrq-trigger' >/dev/null 2>&1
sleep 45
for _ in $(seq 1 20); do
	ssh -o ConnectTimeout=5 -o BatchMode=yes k50 true 2>/dev/null && break
	sleep 8
done

echo "== 5/8 开启 p_cq_cycle 并校验确实写进去了 =="
ssh k50 "sed -i 's/p_fbc_wait=30/p_fbc_wait=30 p_cq_cycle=1/' $OB" 2>/dev/null
GOT=$(ssh k50 "grep -c 'p_cq_cycle=1' $OB" 2>/dev/null || echo 0)
if [ "${GOT:-0}" -lt 1 ]; then
	echo "错误：参数没写进 onebutton.sh（sed 没匹配到 p_fbc_wait=30）。" >&2
	echo "      不要继续 — 否则采集会用默认配置，结果无意义。" >&2
	exit 1
fi
echo "已确认参数在配置里"

echo "== 6/8 熄屏 + 采集 $N 帧 =="
ssh k50 'echo "backlight:0|0" > /sys/kernel/debug/mtkfb 2>/dev/null; echo 4 > /proc/sys/kernel/printk' 2>/dev/null
CAP=$(ssh k50 "sh $OB $N /tmp 2>&1 | tail -2" 2>/dev/null)
echo "$CAP"
case "$CAP" in
*captured*c)  echo "采集有输出" ;;
*) echo "!! 采集没有 captured 行 —— 这次结果不可用于判断修法。" >&2
   echo "!! 先按状态汇总 §七点五 干净重启，再重跑本脚本。" >&2 ;;
esac

echo "== 7/8 关键日志 =="
ssh k50 'echo "CQRING:   $(dmesg | grep -c CQRING)"; dmesg | grep CQRING | tail -1
         echo "CQCYCLE:  $(dmesg | grep -c CQCYCLE)"; dmesg | grep CQCYCLE | tail -1' 2>/dev/null

echo "== 8/8 恢复配置 =="
ssh k50 "sed -i 's/ p_cq_cycle=1//' $OB" 2>/dev/null
LEFT=$(ssh k50 "grep -c 'p_cq_cycle' $OB" 2>/dev/null || echo 0)
echo "恢复后 p_cq_cycle 出现次数: $LEFT （原始为 $ORIG）"

echo
echo "== 判读 =="
echo "  上方 CQRING 行里的 n 值："
echo "    n=1          -> compose 只产出一份 CQ，轮转未发生"
echo "    n>1 + >4.00fps -> 修法成立"
echo "    n>1 + 4.00fps  -> 硬件在帧起始锁存 CQ，需换寄存器路径"
