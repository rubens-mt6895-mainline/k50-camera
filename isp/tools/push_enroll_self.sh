#!/usr/bin/env bash
# WSL-side: push and install the self-service enroll entry
set -u
K=/home/luis/.ssh/k50_key
D=root@10.140.181.68
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o BatchMode=yes -o ConnectTimeout=8"
for i in $(seq 1 20); do
	scp -i $K $OPTS /mnt/d/K50-Debian/tools/enroll_self.sh $D:/tmp/enroll_self.sh >/tmp/s1.err 2>&1 || { echo "retry scp1 $i"; sleep 4; continue; }
	scp -i $K $OPTS /mnt/d/K50-Debian/tools/install_enroll_self.sh $D:/tmp/install_enroll_self.sh >/tmp/s2.err 2>&1 || { echo "retry scp2 $i"; sleep 4; continue; }
	ssh -i $K $OPTS $D 'bash /tmp/install_enroll_self.sh' && break
	echo "retry ssh $i"; sleep 4
done
