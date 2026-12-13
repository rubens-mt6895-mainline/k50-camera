#!/usr/bin/env bash
cd /mnt/d/K50-Debian/refs/stock_hal
echo "=== /sys paths"; strings -a mfp-daemon | grep -E "^/sys|/sys/" | sort -u | head -20
echo "=== ioctl cmds"; strings -a mfp-daemon | grep -E "GF_IOC|_IOC|0x[0-9a-f]{3,}" | sort -u | head -30
echo "=== event names"; strings -a mfp-daemon | grep -iE "SYS_NODE|EVENT_" | sort -u | head -30
echo "=== libs needed"; strings -a mfp-daemon | grep -E "^lib.*\.so" | sort -u | head -20
