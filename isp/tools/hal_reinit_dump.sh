#!/bin/bash
cd /mnt/d/K50-Debian/refs/stock_hal
echo "=== symbol sizes of interest ==="
aarch64-linux-gnu-nm -S --defined-only libgf_hal.so 2>/dev/null | grep -E " (gf_hal_reinit|gf_hal_open|gf_hal_device_enable|gf_hal_download_cfg|gf_hal_common_pre_enroll|gf_hal_common_enroll|gf_hal_invoke_command_ex|gf_hal_device_open)$"
echo
echo "=== gf_hal_reinit body ==="
aarch64-linux-gnu-objdump -d --start-address=0x1e4a0 --stop-address=0x1e88c libgf_hal.so | sed -n '1,400p'
