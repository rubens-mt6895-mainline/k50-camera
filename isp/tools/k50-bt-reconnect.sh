#!/bin/bash
# k50-bt-reconnect.sh -- 周期性主动回连已配对且 Trusted 的 HID 设备。
#
# 为什么需要（2026-10-24）：
#   k50-bt-up.sh 只在开机时拉起控制器并重启 bluetoothd；k50-bt-connectable.sh 只重设
#   connectable 位。两者都不主动发起 connect。实测设备侧一切正常（load_ltks 5 把、
#   Paired/Trusted=yes、hci0 powered connectable le），但 K580/Pebble 的 Connected 一直是 no，
#   键盘自行回连又常被 KDE/BlueZ 时序挡住，于是“蓝牙好了但键鼠用不了”。
#   ⇒ 补一个轮询：只对已配对且 Trusted 的设备尝试 connect，失败静默。
PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin

# Trusted(HID) 设备白名单：只连这些，避免去骚扰手机等非 HID 配对设备。
TARGETS="D0:9A:C1:CF:25:FC D0:9A:C1:CF:25:FD DF:0A:03:B1:45:80 DF:0A:03:B1:45:81"

for m in $TARGETS; do
  info=$(bluetoothctl info "$m" 2>/dev/null)
  # 已连接就跳过
  if echo "$info" | grep -q "Connected: yes"; then
    continue
  fi
  # 必须 Paired + Trusted，否则不碰（避免弹配对框）
  if ! echo "$info" | grep -q "Paired: yes"; then
    continue
  fi
  if ! echo "$info" | grep -q "Trusted: yes"; then
    continue
  fi
  bluetoothctl connect "$m" >/dev/null 2>&1
  sleep 2
  if bluetoothctl info "$m" 2>/dev/null | grep -q "Connected: yes"; then
    logger -t k50-bt-reconnect "reconnected $m"
  fi
done
exit 0
