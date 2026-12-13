#!/bin/bash
set -e
cd /mnt/d/K50-Debian/refs/stock_hal
echo "=== dynamic symbols (gf_ca/gf_ta related) ==="
aarch64-linux-gnu-readelf -Ws libgf_hal.so 2>/dev/null | grep -iE "gf_ca_|gf_ta_|undefined" | head -30
echo
echo "=== strings mentioning reinit / init / download ==="
strings -a libgf_hal.so | grep -iE "^(gf_hal|hal_milan)[a-z_]*$|download_cfg|init_finished|pre_enroll|enable_fp_module|set_active_group" | sort -u | head -60
echo
echo "=== libgf_ca exports ==="
aarch64-linux-gnu-readelf -Ws libgf_ca.so 2>/dev/null | grep -i "FUNC" | head -30
