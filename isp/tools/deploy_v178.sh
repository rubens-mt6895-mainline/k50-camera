#!/bin/bash
# Push v178 to the device, start the enrollment, then stream milestone lines.
set -u
K=/home/luis/.ssh/k50_key
D=root@10.140.181.68
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=6 -o BatchMode=yes"
cd /mnt/d/K50-Debian

for i in $(seq 1 30); do
  scp -O -i $K $OPTS out/ta_host.v178 $D:/opt/goodixta/bin/ >/tmp/scp.err 2>&1 \
    && ssh -i $K $OPTS $D "chmod +x /opt/goodixta/bin/ta_host.v178" >>/tmp/scp.err 2>&1 \
    && break
  echo "[deploy] retry $i"; sleep 5
done
scp -O -i $K $OPTS tools/start_v178_enroll.sh $D:/opt/goodixta/ >/tmp/scp2.err 2>&1

ssh -i $K $OPTS $D "md5sum /opt/goodixta/bin/ta_host.v178; bash /opt/goodixta/start_v178_enroll.sh ./bin/ta_host.v178" 2>&1 | tail -6
