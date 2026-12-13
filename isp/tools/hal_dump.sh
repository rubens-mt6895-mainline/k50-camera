#!/bin/bash
# Dump stock libgf_hal.so disassembly and show a named function
set -u
cd /mnt/d/K50-Debian/refs/stock_hal || exit 1
if [ ! -s /tmp/hal.dis ]; then
  aarch64-linux-gnu-objdump -d --no-show-raw-insn libgf_hal.so > /tmp/hal.dis 2>/dev/null
fi
fn="${1:-gf_hal_common_init_finished}"
echo "=== $fn ==="
awk -v f="<$fn>:" 'index($0,f){p=1} p{print} p&&/^$/{exit}' /tmp/hal.dis | tail -60
