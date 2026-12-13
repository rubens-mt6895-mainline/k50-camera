#!/bin/bash
cd /mnt/d/K50-Debian/refs/stock_hal
aarch64-linux-gnu-objdump -d libgf_hal.so > /tmp/hal.dis 2>/dev/null
python3 - <<'EOF'
import re
lines = open('/tmp/hal.dis', errors='ignore').read().splitlines()
re_func = re.compile(r'^([0-9a-f]{16}) <([^>]+)>:')
re_ins = re.compile(r'^\s+([0-9a-f]+):\s+[0-9a-f]+\s+([a-z0-9.]+)\s*(.*)$')
func = None
rows = []
for i, ln in enumerate(lines):
    m = re_func.match(ln)
    if m:
        func = m.group(2); continue
    mi = re_ins.match(ln)
    if not mi: continue
    op, args, addr = mi.group(2), mi.group(3), mi.group(1)
    if op == 'bl' and 'invoke_command' in args:
        cmd = ln_ = None
        regs = {}
        for j in range(max(0, i-30), i):
            mj = re_ins.match(lines[j])
            if not mj: continue
            if mj.group(2) == 'mov':
                mm = re.match(r'w(\d+), #(0x[0-9a-f]+|\d+)', mj.group(3))
                if mm:
                    regs[int(mm.group(1))] = int(mm.group(2), 0)
        if 0 in regs and 900 <= regs[0] <= 1200: cmd = regs[0]
        if 1 in regs and 1 <= regs[1] <= 0x4000: ln_ = regs[1]
        if 3 in regs and 1 <= regs[3] <= 0x4000: ln_ = regs[3]
        rows.append((func, cmd, ln_, addr))
agg = {}
for f, c, l, a in rows:
    agg.setdefault((f, c, l), []).append(a)
print(f"{'function':46s} {'cmd':>5s} {'len':>6s}  sites")
for (f, c, l), ad in sorted(agg.items(), key=lambda x: (str(x[0][0]), x[0][1] or 0)):
    print(f"{str(f)[:46]:46s} {str(c):>5s} {str(l):>6s}  {len(ad)}  {','.join(ad[:3])}")
EOF
