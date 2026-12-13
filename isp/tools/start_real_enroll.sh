#!/bin/bash
# Start a real enrollment through the D-Bus daemon (user presses the sensor).
set -u
DEV=root@10.140.181.68
KEY=/home/luis/.ssh/k50_key
OPTS="-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o BatchMode=yes"

ssh -i "$KEY" $OPTS "$DEV" 'set -e
systemctl restart goodix-fprintd
sleep 3
: > /var/log/goodix-fprintd-enroll.log
cd /tmp
setsid nohup python3 /usr/local/bin/fp_enroll_client.py enroll 420 > /tmp/enroll_run.log 2>&1 < /dev/null &
sleep 6
echo "--- client log ---"
cat /tmp/enroll_run.log
echo "--- enroll log (first prompts) ---"
grep -aE "press finger|put finger|lift finger|ENROLL status|g_fpTemplateNum|template saved" /var/log/goodix-fprintd-enroll.log | tail -15'
