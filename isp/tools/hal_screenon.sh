set -u
cd /mnt/d/K50-Debian/refs/stock_hal
aarch64-linux-gnu-objdump -d libgf_hal.so > /tmp/hal.dis 2>/dev/null || { echo "objdump failed"; exit 1; }
python3 - <<'PY'
import re
lines=open('/tmp/hal.dis').read().split('\n')
funcs={}; cur=None
for ln in lines:
    m=re.match(r'^([0-9a-f]+) <([^>]+)>:', ln)
    if m: cur=m.group(2); funcs[cur]=[]
    elif cur is not None: funcs[cur].append(ln)
targets=['gf_hal_common_screen_on','gf_hal_common_screen_off','gf_hal_common_set_active_group','gf_hal_common_pre_enroll']
for t in targets:
    hit=[k for k in funcs if k.startswith(t)]
    for k in hit[:1]:
        body=[l for l in funcs[k] if l.strip()]
        print('===',k,len(body),'insns')
        for l in body:
            if re.search(r'strb|#0x41|0x41\]', l):
                print('   ',l.strip())
PY
