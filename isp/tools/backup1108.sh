#!/bin/bash
set -u
OUT=/tmp/fp1108
rm -rf $OUT; mkdir -p $OUT
echo "=== copying ==="
cp -a /var/lib/goodixta $OUT/store 2>/dev/null
cp -a /opt/goodixta $OUT/opt 2>/dev/null
mkdir -p $OUT/logs
cp -a /root/*.log $OUT/logs/ 2>/dev/null
cp -a /tmp/en24.log /tmp/auto_enroll.log /tmp/auth_v2.log $OUT/logs/ 2>/dev/null
[ -d /data/goodixta ] && cp -a /data/goodixta $OUT/data_goodixta 2>/dev/null
echo "=== sizes ==="
du -sh $OUT $OUT/* 2>/dev/null
echo "=== pack ==="
cd /tmp && tar czf /root/fp-work-1108.tgz fp1108 && md5sum /root/fp-work-1108.tgz && ls -l /root/fp-work-1108.tgz
