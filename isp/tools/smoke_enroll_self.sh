#!/usr/bin/env bash
# WSL-side: update enroll_self.sh and smoke test as k50 (no finger, short timeout)
set -u
K=/home/luis/.ssh/k50_key
D=root@10.140.181.68
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes -o ConnectTimeout=8"
for i in $(seq 1 20); do
	scp -i $K $OPTS /mnt/d/K50-Debian/tools/enroll_self.sh $D:/tmp/enroll_self.sh >/tmp/s1.err 2>&1 || { echo "retry $i"; sleep 4; continue; }
	ssh -i $K $OPTS $D 'install -m 755 -o k50 -g k50 /tmp/enroll_self.sh /opt/goodixta/enroll_self.sh && echo installed' && break
	echo "retry ssh $i"; sleep 4
done
ssh -i $K $OPTS $D 'su k50 -c "printf \"\n\n\" | FP_PG_TIMEOUT=8 bash /opt/goodixta/enroll_self.sh 1" 2>&1 | tail -30'
echo "=== tail of run log:"
ssh -i $K $OPTS $D 'tail -6 /home/k50/fp_enroll_last.log'
