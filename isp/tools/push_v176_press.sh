#!/bin/bash
# WSL side: push v176_press.sh and run it (first finger press with vendor order)
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
KEY="$HOME/.ssh/k50_key"
DEV="root@10.140.181.68"

try_scp() { for i in $(seq 1 20); do scp -i "$KEY" $OPTS "$1" "$DEV:$2" 2>/tmp/scp.err && return 0; sleep 4; done
	echo "SCP FAILED: $1"; tail -3 /tmp/scp.err; return 1; }
try_ssh() { for i in $(seq 1 20); do ssh -i "$KEY" $OPTS "$DEV" "$1" 2>/tmp/ssh.err && return 0; sleep 4; done
	echo "SSH FAILED"; tail -3 /tmp/ssh.err; return 1; }

try_scp /mnt/d/K50-Debian/tools/v176_press.sh /tmp/v176_press.sh || exit 1
try_scp /mnt/d/K50-Debian/out/ta_host.v176 /opt/goodixta/bin/ta_host.v176 || exit 1
try_ssh "chmod +x /tmp/v176_press.sh; pkill -f 'fp_enroll_client[.]py'; systemctl stop goodix-fprintd 2>/dev/null; bash /tmp/v176_press.sh"
echo "=== done ==="
