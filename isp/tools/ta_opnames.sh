set -u
cd /mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin
python3 - <<'PY'
data=open('goodixfp.ta','rb').read()
import re
# find all printable strings starting with OPERATION_
pat=re.compile(rb'OPERATION_[A-Z0-9_]{2,40}')
seen=[]
for m in pat.finditer(data):
    s=m.group().decode()
    if s not in seen: seen.append((m.start(),s))
for off,s in seen[:60]:
    print(hex(off), s)
PY
