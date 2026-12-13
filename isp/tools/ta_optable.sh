set -u
python3 - <<'PY'
data=open('/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/bin/goodixfp.ta','rb').read()
import struct,re
# collect strings OPERATION_* with vaddr
pat=re.compile(rb'OPERATION_[A-Z0-9_]{2,40}')
names={}
for m in pat.finditer(data):
    names[0x400000+m.start()]=m.group().decode()
# find tables: sequences of >=5 pointers into names
addrs=[a for a in range(0,len(data)-8,8)]
best=[]
i=0
run=[]
for off in range(0,len(data)-8,4):
    v=struct.unpack_from('<Q',data,off)[0]
    if v in names:
        run.append((off,v))
    else:
        if len(run)>=5: best.append(list(run))
        run=[]
if len(run)>=5: best.append(run)
for r in best[:6]:
    print('table at file 0x%x, vaddr 0x%x, %d entries'%(r[0][0],0x400000+r[0][0],len(r)))
    for i,(o,v) in enumerate(r[:60]):
        print('   [%d] %s'%(i,names[v]))
    print()
PY
