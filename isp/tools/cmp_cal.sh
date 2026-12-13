#!/bin/bash
set -u
cd /mnt/d/K50-Debian
S=out/stock_after/thh/gf_calibration.so
ARCH=out/backup-20261108/fp-work-1108.tgz
ls -l "$S"
rm -rf /tmp/cmp; mkdir -p /tmp/cmp
tar xzf "$ARCH" -C /tmp/cmp fp1108/store/gf_calibration.so 2>/dev/null || echo "extract failed"
ls -l /tmp/cmp/fp1108/store/gf_calibration.so
tail -c +49 "$S" > /tmp/stock_cal_payload.bin
md5sum /tmp/stock_cal_payload.bin /tmp/cmp/fp1108/store/gf_calibration.so
cmp /tmp/stock_cal_payload.bin /tmp/cmp/fp1108/store/gf_calibration.so && echo IDENTICAL || echo DIFFERENT
