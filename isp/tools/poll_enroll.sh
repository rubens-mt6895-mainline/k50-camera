#!/bin/bash
# Poll the live enrollment log for N seconds.
set -u
DEV=root@10.140.181.68
KEY=/home/luis/.ssh/k50_key
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"
SECS=${1:-45}
ssh -i "$KEY" $OPTS "$DEV" "end=\$(( \$(date +%s) + $SECS ))
while [ \$(date +%s) -lt \$end ]; do
  grep -aE 'press finger \\(|ENROLL status=|g_fpTemplateNum=|tplcheck|template saved|SAVE|1107' /var/log/goodix-fprintd-enroll.log | tail -6
  echo '---'
  sleep 12
done
echo '=== client ==='
tail -5 /tmp/enroll_run.log"
