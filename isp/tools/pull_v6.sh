set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
scp $SSHOPTS -O "$DEV:/tmp/v6.log" /mnt/d/K50-Debian/out/v6.log && echo ok
wc -l /mnt/d/K50-Debian/out/v6.log
