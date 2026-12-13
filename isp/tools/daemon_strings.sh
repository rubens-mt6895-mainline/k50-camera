#!/usr/bin/env bash
cd /mnt/d/K50-Debian/refs/stock_hal
echo "=== size/md5"; ls -l mfp-daemon; md5sum mfp-daemon
echo "=== interesting strings"
strings -a mfp-daemon | grep -iE "goodix_fp|/dev/|ioctl|netlink|finger|irq|thh|teei|mfp|GF_" | sort -u | head -60
echo "=== imports"
aarch64-linux-gnu-nm -D --undefined-only mfp-daemon | head -40
