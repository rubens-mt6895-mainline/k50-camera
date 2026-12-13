#!/bin/bash
# pivot_layout.sh - 看清 image mode 的 overlay 组成：下/上层在哪、我们写的东西落在哪个持久目录。
set -u
echo "===== overlay 参数 ====="
grep -E ' / | /opt | /var ' /proc/mounts | head -5
echo
echo "===== 层目录 ====="
for d in /data /data/upper /data/work /mnt/.oldroot /mnt/.oldroot/var/lib/k50 /mnt/.oldroot/var/lib/k50/ro /images; do
	printf "%-32s " "$d"
	if [ -e "$d" ]; then ls -ld "$d" | awk '{print $1, $3":"$4, $NF}'; else echo "(不存在)"; fi
done
echo
echo "===== /data 内容（持久层） ====="
ls -la /data 2>/dev/null | head -20
echo
echo "===== /images 内容（镜像） ====="
ls -la /images 2>/dev/null | head -20
echo
echo "===== 我们写过的文件落在哪一层（只读 squashfs 里应该没有） ====="
for f in /opt/goodixta/fp_enroll_gate.sh /usr/local/bin/k50-fp-enroll /var/lib/goodixta/hmac.key /home/k50/.local/share/applications/k50-fp-enroll.desktop; do
	printf "%-60s " "$f"
	[ -e "$f" ] && echo "存在 $(stat -c '%y %U:%G' "$f")" || echo "缺失"
done
echo
echo "===== 内核与模块 ====="
uname -r
ls /lib/modules/ 2>/dev/null
modinfo goodix_fp 2>/dev/null | head -6 || echo "(goodix_fp 内建或不在模块里)"
echo "cmdline: $(cat /proc/cmdline)"
echo
echo "===== 关键工具是否还在（trixie 升级后） ====="
for b in zstd tar python3 gcc aarch64-linux-gnu-gcc sqlite3 gio gsettings desktop-file-validate; do
	printf "%-26s %s\n" "$b" "$(command -v "$b" || echo '-')"
done
