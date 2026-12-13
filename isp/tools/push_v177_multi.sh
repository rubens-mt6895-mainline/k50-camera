#!/usr/bin/env bash
# WSL-side: push v177_multi.sh and run it detached (no ssh hang)
set -u
K=/home/luis/.ssh/k50_key
D=root@10.140.181.68
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
N=${1:-12}
for i in $(seq 1 20); do
	scp -i $K $OPTS /mnt/d/K50-Debian/tools/v177_multi.sh $D:/tmp/v177_multi.sh >/tmp/scp.err 2>&1 || { echo "retry $i"; sleep 4; continue; }
	ssh -i $K $OPTS $D "mv /tmp/v177_multi.sh /opt/goodixta/v177_multi.sh && chmod +x /opt/goodixta/v177_multi.sh" >/tmp/ssh.err 2>&1 && break
	echo "retry $i"; sleep 4
done
cat /tmp/ssh.err /tmp/scp.err 2>/dev/null | tail -3
ssh -i $K $OPTS $D "systemctl stop goodix-fprintd 2>/dev/null; pkill -f 'fp_enroll_client[.]py'; pkill -f 'cue_watch[.]sh'; pkill -f 'tail -n0 -F'; sleep 1; setsid nohup bash /opt/goodixta/v177_multi.sh $N > /tmp/v177_multi.out 2>&1 < /dev/null & sleep 2; echo started" 2>&1 | tail -3
