#!/bin/bash
# inspect_calib.sh -- 查他们关于 calibration / dac / otp / 空 store 的说法
set -u
R=/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta
echo "=== README: calibration/dac/otp/first-run ==="
grep -n -i 'calibration\|dac\|otp\|first run\|first-run\|empty store\|gf_calibration' $R/README.md | head -40
echo
echo "=== docs/architecture.md: calibration store files ==="
grep -n -i 'gf_calibration\|gf_otp_info\|store file\|/var/lib/goodixta' $R/docs/architecture.md | head -20
echo
echo "=== ta_host.c: dac subcommand + calibration refs ==="
grep -n 'dac\b\|dump_dac\|reprogram_dac\|gf_calibration\|calibration' $R/src/ta_host.c | head -30
echo
echo "=== 890-1000 loader cfg ==="
sed -n '890,1000p' $R/src/ta_host.c
