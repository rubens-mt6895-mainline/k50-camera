#!/bin/bash
L=/root/v187_re10.log
echo "=== tpl/SAVE ==="
grep -E 'tplcheck|finger list@|SAVE|POST_ENROLL|PRE_ENROLL' "$L" | tail -15
echo "=== store ==="
ls -l /var/lib/goodixta/ | grep -i finger
echo "=== running ==="
pgrep -af ta_host.v187 || echo none
