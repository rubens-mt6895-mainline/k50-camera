#!/bin/bash
# k50-bt-up.sh -- 开机把 MTK UART 蓝牙控制器拉起来，并让 bluetoothd 在“控制器已就绪”之后重新初始化。
#
# 历史与原因：
#  2026-10-10 增补 connectable/pairable：冷启动后 BlueZ 不会自动置 connectable（实测 current settings
#    缺 connectable），已配对的键鼠主动回连会被拒（HCI status 0x0e），表现为“开机后蓝牙连不上”。
#  2026-10-10 23:1x 决定性根因（journal 实证）：
#    冷启动实例 bluetoothd[332] 在 22:41:21 打印 "Failed to set mode: Not Supported (0x0c)" ×2，
#    并且只调用 load_link_keys()（Classic 手机键 1 把），**完全没有 load_ltks()** ⇒ 5 个 LE 键
#    （K580 FC/FD、Pebble 80/81、HONOR 的 IRK）没载入 ⇒ 所有 LE 设备退化成 Paired:no，
#    回连被拒并且 KDE 会弹“设备未信任，是否信任”。
#    手工 systemctl restart bluetooth（22:59:05）后日志出现
#      load_link_keys() hci0 keys 1 / load_ltks() hci0 keys 5 / load_irks() hci0 irks 1
#      device_set_bonded() ... setting bonded for device to true ×5，四个 HID 全部恢复 Paired:yes。
#  ⇒ 只把控制器拉起来不够：bluetoothd 早于控制器就绪启动时，它不会重试 LE 初始化，也永不加载 LE 键。
#    因此本脚本在上电 + 开 LE 之后主动重启一次 bluetoothd（等价于用户猜的“慢启动修复”，但机制是顺序）。
PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin

up=0
for i in $(seq 1 6); do
  if hciconfig -a hci0 up; then up=$i; break; fi
  sleep 2
done
if [ "$up" = 0 ]; then
  logger -t k50-bt-up "failed to bring hci0 up"
  echo "failed to bring hci0 up" >&2
  exit 1
fi
btmgmt -i hci0 le on >/dev/null 2>&1
btmgmt -i hci0 connectable on >/dev/null 2>&1
btmgmt -i hci0 pairable on >/dev/null 2>&1
echo "hci0 up + LE on + connectable on (attempt $up)"

# 关键一步：让 bluetoothd 在控制器就绪后重新初始化（否则 LE 键不会被加载）。
sleep 2
if systemctl restart bluetooth; then
  sleep 8
  # 重启后 BlueZ 重新接管适配器，connectable/le 会掉，需要再置一次。
  btmgmt -i hci0 le on >/dev/null 2>&1
  btmgmt -i hci0 connectable on >/dev/null 2>&1
  btmgmt -i hci0 pairable on >/dev/null 2>&1
  ltks=$(journalctl -u bluetooth -b --no-pager 2>/dev/null | grep -c "load_ltks()")
  logger -t k50-bt-up "bluetoothd restarted after controller up (LE bond reload); load_ltks lines=$ltks"
  echo "bluetoothd restarted after controller up; load_ltks lines=$ltks"
else
  logger -t k50-bt-up "bluetooth restart FAILED - LE bonds may stay unloaded"
  echo "bluetooth restart FAILED" >&2
fi

# 保底：k50-bt-connectable.timer（每 5 分钟）会继续维持 connectable。
exit 0
