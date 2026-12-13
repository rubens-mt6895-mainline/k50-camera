set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'pkill -f ta_host; sleep 1; mkdir -p /opt/goodixta/bin /opt/goodixta/ta; ls /opt/goodixta/bin; ls -l /opt/goodixta/ta' 
echo "--- scp v6 ---"
scp $SSHOPTS -O /mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin/ta_host.v6 "$DEV:/opt/goodixta/bin/ta_host.v6" && echo scp-ok
scp $SSHOPTS -O /mnt/d/K50-Debian/tools/v6run.sh "$DEV:/tmp/v6run.sh" && echo scp2-ok
echo "--- run ---"
ssh $SSHOPTS "$DEV" 'sh /tmp/v6run.sh 2>&1 | tail -40'
