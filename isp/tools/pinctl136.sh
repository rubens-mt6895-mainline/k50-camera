set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'echo "== pinctrl dirs =="; ls /sys/kernel/debug/pinctrl 2>/dev/null | head; echo "== gpio136 pinconf =="; for d in /sys/kernel/debug/pinctrl/*/; do f=$d/pinconf-pins; [ -f "$f" ] || continue; echo "-- $d"; grep -E "pin 136|GPIO136|136 " "$f" 2>/dev/null | head -5; done; echo "== gpioinfo 136 =="; command -v gpioinfo >/dev/null && gpioinfo 2>/dev/null | grep -E "line +136" ; echo "== irq 98 details =="; cat /sys/kernel/irq/98/actions 2>/dev/null; echo "== irq rate again =="; a=$(awk "/spi0.0/{print \$2}" /proc/interrupts); sleep 3; b=$(awk "/spi0.0/{print \$2}" /proc/interrupts); echo "3s delta=$((b-a)) ($a -> $b)"'
