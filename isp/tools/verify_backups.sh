#!/usr/bin/env bash
# verify_backups.sh - 列出并校验 outcomputer 里的 K50 备份归档（含内容抽样）。
set -u
BASE="/mnt/f/LuisData/DeepSeek Harness/WorkSpace/outcomputer"
for d in "$BASE"/K50-backup-*; do
	[ -d "$d" ] || continue
	echo "########## $d"
	ls -lh "$d"
	for f in "$d"/*.tar.gz "$d"/*.tar.zst; do
		[ -f "$f" ] || continue
		echo "--- $(basename "$f")"
		case "$f" in
		*.zst) n=$(tar --zstd -tf "$f" | wc -l); top=$(tar --zstd -tf "$f" | head -6) ;;
		*.gz)  n=$(tar tzf "$f" | wc -l);           top=$(tar tzf "$f" | head -6) ;;
		esac
		echo "    entries: $n"
		printf '%s\n' "$top" | sed 's/^/      /'
	done
done
