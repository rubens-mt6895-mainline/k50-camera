#!/usr/bin/env bash
# WSL-side: push v177 + press script, then run one press
set -u
K=/home/luis/.ssh/k50_key
D=root@10.140.181.68
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
V=v177
for i in $(seq 1 20); do
	s=""
	for f in /mnt/d/K50-Debian/out/ta_host.$V /mnt/d/K50-Debian/tools/v177_press.sh; do
		scp -i $K $OPTS "$f" $D:/tmp/ >/tmp/scp.err 2>&1 || s=1
	done
	ssh -i $K $OPTS $D "mv /tmp/ta_host.$V /opt/goodixta/bin/ta_host.$V && mv /tmp/v177_press.sh /opt/goodixta/v177_press.sh && chmod +x /opt/goodixta/v177_press.sh && md5sum /opt/goodixta/bin/ta_host.$V" >/tmp/ssh.err 2>&1 && break
	echo "retry $i"; sleep 4
done
cat /tmp/ssh.err /tmp/scp.err 2>/dev/null | tail -5
ssh -i $K $OPTS $D "systemctl stop goodix-fprintd 2>/dev/null; pkill -f 'fp_enroll_client[.]py'; pkill -f 'cue_watch[.]sh'; sleep 1; bash /opt/goodixta/v177_press.sh 1" 2>&1 | tail -45
ssh -i $K $OPTS $D "tail -25 /tmp/v177p.log" 2>&1 | tail -30
