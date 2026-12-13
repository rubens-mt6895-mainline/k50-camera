#!/bin/bash
# tail_fake1107.sh [N] -- 看 fake1107 那次跑的收尾：重链、恢复、SAVE、退出码
set -u
N=${1:-2}
L="/tmp/fake_$N.log"
echo "== counts =="
for pat in 'NEED_RESET' 'heavy recovery' 'RECOVERED' 'RESUME_ENROLL status' 'milan_set_mode(6)' 'abort' 'v169'; do
	printf '%-24s %s\n' "$pat" "$(grep -ac "$pat" "$L" 2>/dev/null || echo 0)"
done
echo "== recovery / chain lines =="
grep -aE 'heavy recovery|\[rec\] (enroll|S?[0-9]|enroll-abort)|RECOVERED|RESUME_ENROLL|DETECT status|INIT |SCREEN_ON|abort|v169' "$L" | tail -25
echo "== end of log =="
grep -aE 'SAVE final|POST_ENROLL|ENUMERATE|done|exit=' "$L" | tail -8
tail -4 "$L"
