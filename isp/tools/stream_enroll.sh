#!/bin/bash
# Live view of /tmp/auto_enroll.log: only milestone lines + a 20 s heartbeat.
# 1107 / dac-error floods are filtered out but counted in the heartbeat.
set -u
DEV=root@10.140.181.68
SSHOPTS="-i $HOME/.ssh/k50_key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=6 -o ServerAliveInterval=10 -o BatchMode=yes"

hb() {
  while :; do
    info=$(ssh $SSHOPTS $DEV "pgrep -f 'ta_host.v1[78][0-9] .*enroll' >/dev/null && echo RUN || echo STOP; echo -n 'tpl='; grep -oE 'tpl=[0-9]+' /tmp/auto_enroll.log 2>/dev/null | tail -1 | cut -d= -f2; echo -n ' 1107x'; grep -c 1107 /tmp/auto_enroll.log 2>/dev/null" 2>/dev/null | tr '\n' ' ')
    echo "$(date +%T) [状态] ${info:-设备离线}"
    sleep 20
  done
}
hb &

while :; do
  ssh $SSHOPTS $DEV 'tail -n 0 -F /tmp/auto_enroll.log 2>/dev/null' \
    | stdbuf -oL grep --line-buffered -aE \
      'press finger|PRESS detected|PGWATCH: timeout|ENROLL status=|tplcheck|SAVE|POST_ENROLL|done:' \
    | while IFS= read -r line; do printf '%s  %s\n' "$(date +%T)" "$line"; done
  echo "$(date +%T) [stream] 断开，3 秒后重连..."
  sleep 3
done
