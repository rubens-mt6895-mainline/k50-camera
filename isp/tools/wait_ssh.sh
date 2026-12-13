#!/bin/bash
# Poll until the device's sshd accepts connections again.
HOST=root@10.140.181.68
KEY=~/.ssh/k50_key
for i in $(seq 1 10); do
	out=$(ssh -i "$KEY" -o BatchMode=yes -o StrictHostKeyChecking=no \
		-o ConnectTimeout=4 "$HOST" 'echo SSH_OK; systemctl is-active ssh sshd 2>/dev/null; uptime -p' 2>&1 | tail -3)
	echo "[$i] $out"
	case "$out" in *SSH_OK*) exit 0;; esac
	sleep 6
done
echo "ssh never came back"
exit 1
