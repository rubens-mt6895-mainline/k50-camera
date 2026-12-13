#!/bin/bash
# health_check.sh - pivot/overlay 搬家后的体检：系统身份、挂载结构、我们的部署与传感器状态。
set -u
echo "===== 1. 系统身份 ====="
uname -a
cat /etc/debian_version 2>/dev/null
head -2 /etc/os-release
echo "uptime: $(uptime)"
echo
echo "===== 2. 挂载结构（是否有 overlay / pivot） ====="
findmnt -o TARGET,SOURCE,FSTYPE,OPTIONS --real 2>/dev/null | head -25
echo "--- /etc/fstab"
cat /etc/fstab 2>/dev/null
echo
echo "===== 3. 根文件系统是否是 overlay，数据落在哪 ====="
for p in / /opt /opt/goodixta /var /var/lib/goodixta /home/k50; do
	printf "%-22s " "$p"
	stat -f -c '%T' "$p" 2>/dev/null || echo "?"
done
echo "--- df"
df -h / /opt /var /home 2>/dev/null | head -8
echo
echo "===== 4. 我们的部署 ====="
ls -l /opt/goodixta/ 2>/dev/null | head -10
ls -l /opt/goodixta/bin/ 2>/dev/null | tail -6
ls -l /opt/goodixta/ta/ 2>/dev/null
md5sum /opt/goodixta/ta/goodixfp.ta 2>/dev/null
ls -l /opt/goodixta/*.sh /usr/local/bin/k50-* 2>/dev/null
echo "--- store"
ls -la /var/lib/goodixta/ 2>/dev/null
echo
echo "===== 5. 设备节点与服务 ====="
ls -l /dev/goodix_fp 2>/dev/null || echo "!!! /dev/goodix_fp 不存在"
systemctl is-active goodix-fprintd.service 2>/dev/null
systemctl is-enabled goodix-fprintd.service 2>/dev/null
lsmod | grep -iE 'goodix|fp' || echo "(lsmod 无 goodix)"
echo
echo "===== 6. 传感器 sysfs ====="
for d in /sys/bus/spi/devices/*/; do
	[ -e "$d/uevent" ] && grep -H . "$d/uevent" 2>/dev/null | head -4
done
ls -d /sys/class/goodix* 2>/dev/null || true
echo
echo "===== 7. 桌面入口 ====="
cat /home/k50/.local/share/applications/k50-fp-enroll.desktop 2>/dev/null | grep -E '^(Name|Exec|Terminal)=' || echo "(菜单项丢失)"
echo
echo "===== 8. 最近内核日志里的传感器消息 ====="
dmesg 2>/dev/null | grep -iE 'goodix|gf_|spi' | tail -12
echo
echo "===== 9. ssh/网络 ====="
ip -4 addr show 2>/dev/null | grep -E 'inet ' | head -4
