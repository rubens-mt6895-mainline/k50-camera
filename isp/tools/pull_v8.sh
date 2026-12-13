set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
for i in $(seq 1 20); do scp $SSHOPTS -O "$DEV:/tmp/v8.log" /mnt/d/K50-Debian/out/v8.log >/dev/null 2>&1 && break; sleep 3; done
wc -l /mnt/d/K50-Debian/out/v8.log
