#!/usr/bin/env bash
# backup_workspace.sh - 把 D:\K50-Debian 里「不可再生 / 重做很麻烦」的东西压成 zstd 归档。
#
# 用法：
#   bash tools/backup_workspace.sh critical   # 核心集（源码/文档/RE/引用/构建脚本/git），几百 MB
#   bash tools/backup_workspace.sh full       # 除 mt6895-mainline 内核克隆与 tmp 之外的全部
#
# 产物放到 F:\LuisData\DeepSeek Harness\WorkSpace\outcomputer\K50-backup-<ts>\（用户交付偏好）。
set -eu
MODE=${1:-critical}
TS=${K50_BK_TS:-$(date +%Y%m%d-%H%M%S)}
SRC=/mnt/d/K50-Debian
DST="/mnt/f/LuisData/DeepSeek Harness/WorkSpace/outcomputer/K50-backup-${K50_BK_DIRTS:-$TS}"
mkdir -p "$DST"

CRIT=(src tools docs re refs dt scripts vendor_touch fp_captured fp_pkg kernel-modules dist boot_v50
      report_1016 report-1019 report-1026 ramdisk_check schematic hyperos_assets remote repos
      Redmi_K50_驱动提取包 .git .github
      README_CAMERA.md K50-Debian.code-workspace docs_repo_README.md md_irq_skeleton.c .gitignore .gitattributes)

case "$MODE" in
critical)
	OUT="$DST/K50-Debian-critical-$TS.tar.zst"
	ARGS=()
	for p in "${CRIT[@]}"; do [ -e "$SRC/$p" ] && ARGS+=("$p"); done
	;;
full)
	OUT="$DST/K50-Debian-full-$TS.tar.zst"
	ARGS=()
	while IFS= read -r p; do
		case "$p" in
		mt6895-mainline|tmp|./mt6895-mainline|./tmp) continue ;;
		esac
		ARGS+=("$p")
	done < <(cd "$SRC" && ls -A)
	;;
*) echo "用法: $0 [critical|full]" >&2; exit 2 ;;
esac

echo "== mode=$MODE  items=${#ARGS[@]}  -> $OUT"
tar --zstd -cf "$OUT" -C "$SRC" "${ARGS[@]}"
ls -lh "$OUT"
md5sum "$OUT"
echo "$DST" | tee -a /tmp/k50_bk_dir.txt
