set -u
python3 - <<'PY'
import re
lines=open('/tmp/hal.dis').read().split('\n')
funcs={}; cur=None
for ln in lines:
    m=re.match(r'^([0-9a-f]+) <([^>]+)>:', ln)
    if m: cur=m.group(2); funcs[cur]=[]
    elif cur is not None: funcs[cur].append(ln)
k=[k for k in funcs if k.startswith('gf_hal_common_screen_on')][0]
print('\n'.join(l for l in funcs[k] if l.strip()))
PY
