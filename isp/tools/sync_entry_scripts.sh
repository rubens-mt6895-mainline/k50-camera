#!/usr/bin/env bash
# sync_entry_scripts.sh - 从 tools/install_fp_shortcut.sh 的 heredoc 抽出设备端脚本，
# 保持仓库副本与安装器单一事实源（2026-10-31）。
set -eu
cd "$(dirname "$0")"
SRC=install_fp_shortcut.sh
awk '/<<.EOF_GATE./{flag=1;next} /^EOF_GATE$/{flag=0} flag'  "$SRC" > fp_enroll_gate.sh
awk '/<<.EOF_LAUNCH./{flag=1;next} /^EOF_LAUNCH$/{flag=0} flag' "$SRC" > k50-fp-enroll-gate
chmod 0755 fp_enroll_gate.sh k50-fp-enroll-gate
echo "synced:"
ls -l fp_enroll_gate.sh k50-fp-enroll-gate
head -2 fp_enroll_gate.sh
echo ---
head -2 k50-fp-enroll-gate
