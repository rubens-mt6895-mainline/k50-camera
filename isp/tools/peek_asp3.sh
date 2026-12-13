#!/bin/bash
uptime
pgrep -af ta_host | head -3
echo "--- milestones ---"
grep -aE 'ASP switch|PRESS detected|ENROLL status=|tplcheck|finger list@|early SAVE|SAVE final|POST_ENROLL|asp_template|ready save so|fail to save' /root/asp_on3.log 2>/dev/null | tail -30
echo "--- asp files ---"
ls -l /var/lib/goodixta/ | grep -a asp_template || echo no-asp-files
echo "--- log size ---"
wc -l /root/asp_on3.log 2>/dev/null
