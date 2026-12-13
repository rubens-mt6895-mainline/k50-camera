#!/bin/bash
# Stream milestones from device en24.log
KEY='press finger|PRESS detected|PGWATCH|ENROLL status=|tplcheck|finger list@|SAVE|POST_ENROLL|done:|v187 pre-capture'
ssh -i /root/.ssh/k50_key -o StrictHostKeyChecking=no -o ServerAliveInterval=15 root@10.140.181.68 \
  "tail -n 0 -F /tmp/en24.log" 2>/dev/null | stdbuf -oL grep --line-buffered -E "$KEY"
