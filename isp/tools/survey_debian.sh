#!/bin/sh
# Read-only survey of the freshly flashed Debian side.
set -u
echo "== kernel =="; uname -r; uptime
echo "== /opt =="; ls -la /opt 2>&1 | head -20
echo "== /opt/goodixta =="; ls -laR /opt/goodixta 2>&1 | head -40
echo "== store =="; ls -la /var/lib/goodixta 2>&1 | head -20
echo "== devices =="; ls -l /dev/goodix_fp /dev/teei* 2>&1
echo "== modules =="; lsmod 2>/dev/null | grep -iE "goodix|gf_" ; echo "---"
echo "== spi =="; ls /sys/bus/spi/devices/ 2>&1 | head
echo "== disks =="; df -h | head -12
echo "== users =="; id k50 2>&1; id -un
echo "== toolchain =="; ls /usr/local/bin | head -20
