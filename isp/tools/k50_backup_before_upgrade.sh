#!/bin/bash
# K50 (rubens/mt6895) 升级 Debian 13 之前的备份脚本
# 在设备上以 root 运行：  bash /root/k50_backup_before_upgrade.sh
#
#   --list     只列出将要打包的路径并检查是否存在（不写任何东西）
#   --all      连大文件一起打包（相机裸帧 .yuyv、expdb 转储、全部 boot*.img）
#   默认       打包 P0（丢了要重做）+ P1（省时间的脚本/日志/备份）
#
# 产物： /root/upgrade-backup/k50-<时间戳>.tar.gz  + 同名 .sha256 + manifest/
# 恢复： tar -C / -xzf k50-<时间戳>.tar.gz
set -u

OUT=${OUT:-/root/upgrade-backup}
STAMP=$(date +%Y%m%d-%H%M%S)
MODE=default
for a in "$@"; do
  case "$a" in
    --list) MODE=list ;;
    --all)  MODE=all ;;
  esac
done

# ---------------- P0：丢了就要重做 / 无法重建 ----------------
P0_FILES=(
  # 指纹：TA 补丁后的信任端 + 主机工具链（proven md5 d723e2269b201ba9fa8b32fdac2da483）
  /opt/goodixta
  # 指纹持久化存储：模板 + hmac.key + 校准缓存（丢了要重新录入，hmac.key 丢了模板作废）
  /var/lib/goodixta
  # 非 apt 包管理的固件（dpkg -S 全部 UNOWNED）——蓝牙/WiFi/触摸
  /lib/firmware/soc7_0_ram_bt_1b_t_1_hdr.bin
  /lib/firmware/soc7_0_ram_mcu_1b_t_1_hdr.bin
  /lib/firmware/soc7_0_ram_wmmcu_1b_t_1_hdr.bin
  /lib/firmware/WIFI_RAM_CODE_soc7_0_1b_t_1.bin
  /lib/firmware/BT_FW.cfg
  /lib/firmware/conninfra.cfg
  /lib/firmware/mediatek/mt6895
  /lib/firmware/st_fts_L11a.ftb
  /lib/firmware/novatek_nt36672e_l16_fw01.bin
  /lib/firmware/novatek_nt36672e_l16_fw02.bin
  # 自写 systemd 单元
  /etc/systemd/system/goodix-fpd.service
  /etc/systemd/system/goodix-fprintd.service
  /etc/systemd/system/k50-dpms.service
  /etc/systemd/system/k50-bt-up.service
  /etc/systemd/system/k50-bt-connectable.service
  /etc/systemd/system/k50-bt-connectable.timer
  /etc/systemd/system/bt-hid-autoconnect.service
  /etc/systemd/system/bt-agent-auto.service
  /etc/systemd/system/k50-audio-amp.service
  /etc/systemd/system/k50-wifi-dhcp.service
  /etc/systemd/system/cam-camera.service
  /etc/systemd/system/cam-four-nodes.service
  /etc/systemd/system/md-boot.service
  /etc/systemd/logind.conf.d/10-k50-powerkey.conf
  /etc/sddm.conf.d/10-k50.conf
  /etc/udev/rules.d/99-goodix-fp.rules
  /etc/dbus-1/system.d/net.reactivated.Fprint.conf
  # PAM 指纹链路
  /etc/pam.d/common-auth
  /etc/pam.d/goodix-user
  /etc/pam.d/goodix-probe
  /etc/goodix-fp-pam.users
  /etc/goodix-fp-hint.txt
  # 自写命令
  /usr/local/bin/goodix-fp-pam
  /usr/local/bin/goodix-fprintd
  /usr/local/bin/goodix-fp-status
  /usr/local/bin/goodix-fp-restore
  /usr/local/bin/goodix-fp-syncslots
  /usr/local/bin/goodix-fp-verify
  /usr/local/bin/goodix-fp-test
  /usr/local/bin/fp-enroll
  /usr/local/bin/fp-enroll.bak
  /usr/local/bin/fp-enroll.bak2
  /usr/local/bin/finger-presence-probe
  /usr/local/sbin/k50-bt-up.sh
  /usr/local/sbin/k50-bt-connectable.sh
  /usr/local/sbin/bt-hid-autoconnect.sh
  /usr/local/sbin/bt-hid-autoconnect.sh.new
  /usr/local/sbin/bt-agent-auto.sh
  # 息屏守护（KWin DPMS 协议客户端）
  /opt/k50-dpms
  # 蓝牙 bond（5 个设备 + settings）
  /var/lib/bluetooth
  /etc/bluetooth/main.conf
  # WiFi 密码
  /etc/NetworkManager/system-connections
  # 显示 / 系统杂项
  /etc/X11/xorg.conf.d/20-mtk-fbdev.conf
  /etc/apt/sources.list
  /etc/apt/sources.list.d
  /etc/hosts
  # 相机 out-of-tree 模块（GitHub 仓已有源码，这里是设备侧现成件）
  /root/cam_cap.ko
  /root/cam_cap_bufsz.ko
  /root/cam_cap_bufsz2.ko
  /root/cam_cap_auxawb.ko
  /root/cam_cap_names.ko
  /root/cam_cap_af0.ko
  /root/cam_cap_c5.ko
  /root/cam_cap_dist.ko
  /root/cam_cap_new.ko
  /root/cam_cap_v2.ko
  /root/cam_rails.ko
  /root/cam_clk.ko
  /root/cam_clk2.ko
  /root/cam_clk3.ko
  /root/cam_clk3_g0.ko
  /root/cam_genpd.ko
  /root/cam_gpio.ko
  /root/cam_ovl.ko
  /root/cam_pwr.ko
  /root/cam_pwr2.ko
  /root/cam_mmtest.ko
  /root/ovl_i2c4.ko
  /root/ovl_i2c4b.ko
  /root/v4l2
  /root/ccci_md.ko
  /root/ccci_md2.ko
  /root/ccci_md_camdtb.ko
  /root/mclk.ko
  /root/mclk2.ko
  /root/scpsys.ko
  /root/clkcam.ko
  /root/m6315.ko
  # 启动镜像：当前可用 + 已知可回滚
  /root/boot_a_cur.img
  /root/boot_now.bin
  /root/boot_btfw_lefix.img
  /root/mainline_boot_a.img
  # 桌面与用户数据（.cache 会单独排除）
  /home/k50
)

# ---------------- P1：省时间（可重建但很烦） ----------------
P1_FILES=(
  /root/pam-backup-20261001
  /root/fp_tpl_backup_20261006-223632
  /root/fp_store_snapshot_0010
  /root/fp_store_kcmtest_20261007-000523
  /root/fp_store_replaced_20261007-000615
  /root/fp_store_replaced_20261007-000657
  /root/k50-lockfix-backup-20261006-213712
  /root/kscreen-backup-1791295257
  /root/asp_rename_backup
  /root/fprintd-deleted
  /root/fprintd-replaced
  /root/debs
  /root/x44
  /root/afcurve
  /root/out
  /root/fp_autoenter.py
  /root/fp_cued_auth.py
)

EXCLUDES=(
  --exclude=root/upgrade-backup
  --exclude=home/k50/.cache
  --exclude=home/k50/.local/share/baloo
  --exclude=var/cache/apt
  --exclude=root/__pycache__
  --exclude=opt/goodixta/bin/ta_host.v85d-gdb*
  --exclude=opt/goodixta/bin/tadump_bin
)

# /root 下需要收的散件（脚本、日志、证据、boot 备份）
ROOT_GLOBS=( '/root/*.sh' '/root/*.py' '/root/*.log' '/root/*.txt' '/root/*.json' '/root/*.md' '/root/*.cfg' )

list_of() {   # 展开一个路径集合，逐行输出真实存在的路径
  local p
  for p in "$@"; do
    if [ -e "$p" ]; then echo "$p"; else echo "!MISSING $p" >&2; fi
  done
}

# ---------------- --list：只检查 ----------------
if [ "$MODE" = list ]; then
  echo "== P0（必留）=="
  list_of "${P0_FILES[@]}" | sed 's|^|  |'
  echo "== P1（值得留）=="
  list_of "${P1_FILES[@]}" | sed 's|^|  |'
  echo "== /root 散件 =="
  for g in "${ROOT_GLOBS[@]}"; do
    # shellcheck disable=SC2086
    n=$(ls $g 2>/dev/null | wc -l); echo "  $g : $n 个"
  done
  echo "== 体积参考 =="
  du -sh /opt/goodixta /var/lib/goodixta /home/k50 /var/lib/bluetooth /lib/firmware/mediatek 2>/dev/null
  du -sh /root/*.sh /root/*.py 2>/dev/null | tail -1
  exit 0
fi

# ---------------- 打包 ----------------
mkdir -p "$OUT" || { echo "!! 无法创建 $OUT"; exit 1; }
TAR="$OUT/k50-$STAMP.tar.gz"
LOG="$OUT/k50-$STAMP.filelist"
MAN="$OUT/k50-$STAMP.manifest"
mkdir -p "$MAN" || exit 1

# 清单：先把要打包的路径（相对 /）写成列表文件
: > "$LOG"
{ list_of "${P0_FILES[@]}"; list_of "${P1_FILES[@]}"; } 2>/dev/null >> "$LOG"
for g in "${ROOT_GLOBS[@]}"; do
  # shellcheck disable=SC2086
  ls $g 2>/dev/null >> "$LOG"
done
if [ "$MODE" = all ]; then
  ls /root/*.yuyv /root/*.img /root/*.bin 2>/dev/null >> "$LOG"
  echo "/root/boot_btfw_stock.img" >> "$LOG"
fi
sort -u "$LOG" -o "$LOG"

# 快照系统事实，方便恢复后比对
{
  echo "### uname"; uname -a
  echo "### cmdline"; cat /proc/cmdline
  echo "### lsblk"; lsblk -o NAME,SIZE,PARTLABEL,FSTYPE,MOUNTPOINT
  echo "### fstab"; cat /etc/fstab
  echo "### blkid"; blkid
  echo "### python"; python3 -VV
  echo "### debian"; cat /etc/debian_version; cat /etc/os-release
  echo "### dpkg selections"; dpkg --get-selections
  echo "### unit files"; systemctl list-unit-files --no-pager
  echo "### custom unit state"; for u in goodix-fpd goodix-fprintd k50-dpms k50-bt-up k50-bt-connectable.timer bt-hid-autoconnect bt-agent-auto k50-audio-amp k50-wifi-dhcp cam-camera cam-four-nodes md-boot; do printf "%-26s %s\n" "$u" "$(systemctl is-enabled "$u" 2>&1)"; done
  echo "### bluetooth devices"; bluetoothctl devices 2>/dev/null
  echo "### nmcli connections"; nmcli -g NAME,TYPE,DEVICE connection show 2>/dev/null
  echo "### key md5"; md5sum /opt/goodixta/bin/ta_host /opt/goodixta/ta/goodixfp.ta /var/lib/goodixta/finger_0_0.so /var/lib/goodixta/hmac.key /usr/local/bin/goodix-fprintd /usr/local/bin/goodix-fp-pam 2>/dev/null
  echo "### enabled custom"; ls -l /etc/systemd/system/*.wants/ 2>/dev/null
} > "$MAN/system-facts.txt" 2>&1

echo "[backup] 打包中… 清单 $(wc -l < "$LOG") 项 -> $TAR"
tar -C / -czf "$TAR" "${EXCLUDES[@]}" --warning=no-file-changed -T "$LOG" 2> "$OUT/k50-$STAMP.tar.err"
rc=$?
echo "[backup] tar rc=$rc  size=$(stat -c %s "$TAR" 2>/dev/null)  错误行=$(wc -l < "$OUT/k50-$STAMP.tar.err")"
grep -vE "file changed as we read it|socket ignored|Cannot stat" "$OUT/k50-$STAMP.tar.err" | head -20
tar -tzf "$TAR" | wc -l
sha256sum "$TAR" | tee "$TAR.sha256"
cp "$LOG" "$MAN/" ; cp "$OUT/k50-$STAMP.tar.err" "$MAN/"
tar -czf "$MAN.tgz" -C "$OUT" "$(basename "$MAN")" && echo "[backup] manifest -> $MAN.tgz"
echo
echo "== 取回 PC（在 Windows 上跑）=="
echo "  scp -i \$env:USERPROFILE\\.ssh\\k50_key root@10.140.181.68:$TAR ."
echo "== 恢复（新系统里）=="
echo "  tar -C / -xzf $(basename "$TAR")   # 然后按 docs/DEBIAN13_UPGRADE_KEEP.md §6 复核单元/权限"
