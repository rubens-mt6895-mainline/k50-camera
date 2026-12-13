set -u
DEV=root@10.140.181.68
KEY=$HOME/.ssh/k50_key
SSHOPTS="-i $KEY -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
ssh $SSHOPTS "$DEV" 'for i in 1 2 3 4 5 6; do printf "%s irq=%s finger=%s powered=%s\n" "$(date +%H:%M:%S)" "$(awk "/spi0.0/{print \$2}" /proc/interrupts)" "$(cat /sys/bus/spi/devices/spi0.0/finger)" "$(cat /sys/bus/spi/devices/spi0.0/powered 2>/dev/null)"; sleep 2; done; uptime'
