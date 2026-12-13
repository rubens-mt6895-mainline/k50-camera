#!/bin/bash
echo "uptime: $(uptime -p)  boot: $(date -d @$(( $(date +%s) - $(cut -d. -f1 /proc/uptime) )) '+%F %T')"
echo "--- /opt/goodixta ---"
ls -l /opt/goodixta 2>&1 | head
echo "--- bin ---"
ls -l /opt/goodixta/bin 2>&1 | tail -6
echo "--- store ---"
ls /var/lib/goodixta 2>&1 | wc -l
echo "--- root tgz ---"
ls -l /root/fp-work-1108.tgz 2>&1
