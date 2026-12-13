#!/bin/bash
# Supervisor: keep an enroll session alive and stream its log to stdout.
# Survives device reboots/disconnects (restarts the session from scratch).
# Usage: enroll_supervisor.sh [rounds] [max_seconds]
set -u
DEV=root@10.140.181.68
ROUNDS=${1:-12}
MAXS=${2:-2400}
SSHOPTS="-i $HOME/.ssh/k50_key -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=6 -o ServerAliveInterval=10 -o BatchMode=yes"
deadline=$(( $(date +%s) + MAXS ))
round=0

ts() { date +%T; }

while [ "$(date +%s)" -lt "$deadline" ]; do
  if ! ssh $SSHOPTS $DEV true 2>/dev/null; then
    echo "$(ts) [sup] 设备不在线，等待重连..."
    sleep 5
    continue
  fi

  alive=$(ssh $SSHOPTS $DEV "pgrep -f 'ta_host.v174 .*enroll' | head -1" 2>/dev/null)
  if [ -z "$alive" ]; then
    round=$((round+1))
    echo "$(ts) [sup] 启动录入会话 (第 $round 次尝试，共 $ROUNDS 轮模板)"
    ssh $SSHOPTS $DEV "bash /opt/goodixta/start_enroll_session.sh" 2>&1 | sed 's/^/    /'
    sleep 4
  fi

  # stream; exits when ssh dies or the session ends
  ssh $SSHOPTS $DEV 'tail -F -n 8 /tmp/auto_enroll.log 2>/dev/null' \
    | stdbuf -oL grep --line-buffered -aE \
      'press finger|PRESS detected|PGWATCH: timeout|PGWATCH: .*mean=|ENROLL status|template|tpl|SAVE|1107|POST_ENROLL|done:|error' \
    | while IFS= read -r line; do printf '%s  %s\n' "$(ts)" "$line"; done

  echo "$(ts) [sup] 日志流中断"
  if ssh $SSHOPTS $DEV "grep -qa 'SAVE' /tmp/auto_enroll.log && grep -qaE 'done:|POST_ENROLL' /tmp/auto_enroll.log && echo FIN" 2>/dev/null | grep -q FIN; then
    echo "$(ts) [sup] 检测到录入收尾（POST_ENROLL/SAVE），结束监督"
    break
  fi
  sleep 3
done
echo "$(ts) [sup] supervisor exit"
