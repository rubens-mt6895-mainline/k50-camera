#!/bin/bash
set -e
cd /root
echo "--- unpack ---"
rm -rf /root/fp1108
tar xzf /root/fp-work-1108.tgz -C /root
ls -l /root/fp1108
echo "--- restore store ---"
mkdir -p /var/lib/goodixta
cp -a /root/fp1108/store/. /var/lib/goodixta/
chown -R k50:k50 /var/lib/goodixta
ls -l /var/lib/goodixta | sed 's/  */ /g'
echo "--- restore opt ---"
mkdir -p /opt/goodixta
cp -a /root/fp1108/opt/. /opt/goodixta/
chmod +x /opt/goodixta/bin/* 2>/dev/null || true
ls -l /opt/goodixta/bin | sed 's/  */ /g' | tail -12
