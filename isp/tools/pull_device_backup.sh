#!/usr/bin/env bash
# pull_device_backup.sh - 把设备 /root/k50_backup_*.tar.gz 拉到 F: 的 outcomputer，并记录路径。
set -eu
TS=$(date +%Y%m%d-%H%M%S)
DST="/mnt/f/LuisData/DeepSeek Harness/WorkSpace/outcomputer/K50-backup-$TS"
mkdir -p "$DST"
scp -i "$HOME/.ssh/k50_key" -o BatchMode=yes root@10.140.181.68:'/root/k50_backup_*.tar.gz' "$DST"/
ls -lh "$DST"
echo "$DST" | tee /tmp/k50_bk_dir.txt
