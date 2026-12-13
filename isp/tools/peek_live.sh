#!/bin/bash
# one-line status for the running enroll session
L=/root/live.log
[ -f "$L" ] || { echo "state=NOLOG press=0 enroll=0 qual=0 tpl=[]"; exit 0; }
p=$(grep -ac 'PRESS detected' "$L" 2>/dev/null); p=${p:-0}
e=$(grep -ac 'ENROLL status=' "$L" 2>/dev/null); e=${e:-0}
q=$(grep -ac 'image_quality(' "$L" 2>/dev/null); q=${q:-0}
t=$(grep -a 'tplcheck' "$L" 2>/dev/null | tail -1 | tr -d '\n')
run=STOP; pgrep -f 'ta_host.v1[0-9][0-9] ' >/dev/null && run=RUN
echo "state=$run press=$p enroll=$e qual=$q tpl=[$t]"
