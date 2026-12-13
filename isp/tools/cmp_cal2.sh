#!/bin/bash
set -u
cd /mnt/d/K50-Debian
echo "=== stock head ==="
xxd -l 64 out/stock_after/thh/gf_calibration.so
echo "=== ours head ==="
xxd -l 64 /tmp/cmp/fp1108/store/gf_calibration.so
echo "=== stock tail ==="
xxd -s -64 out/stock_after/thh/gf_calibration.so
echo "=== ours tail ==="
xxd -s -64 /tmp/cmp/fp1108/store/gf_calibration.so
echo "=== other stock object sizes ==="
ls -l out/stock_after/thh/ | sed 's/  */ /g'
