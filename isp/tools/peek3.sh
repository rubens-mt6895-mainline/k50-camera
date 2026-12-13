set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'echo "== irq changes =="; cat /tmp/irq3.log 2>/dev/null | tail -25; echo "== irq_type hist =="; grep -o "irq_type=0x[0-9a-f]*" /tmp/pt3.log 2>/dev/null | sort | uniq -c; echo "== last lines =="; tail -4 /tmp/pt3.log 2>/dev/null; echo "== host alive =="; pgrep -af "ta_host" | head -3'
