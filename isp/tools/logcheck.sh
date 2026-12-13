#!/bin/bash
# Show enrollment milestones + flood counters from the device log.
set -u
ssh -i /root/.ssh/k50_key -o StrictHostKeyChecking=no -o ConnectTimeout=6 \
	root@10.140.181.68 'grep -aE "press finger|PRESS detected|PGWATCH|tplcheck|ENROLL status|POST_ENROLL|PRE_ENROLL|loader]|SAVE" /tmp/auto_enroll.log | tail -25; echo "=== 1107 count:"; grep -ac 1107 /tmp/auto_enroll.log'
