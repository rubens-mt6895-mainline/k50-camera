import re, sys
path = "/tmp/hal.dis"
func = None
lines = open(path, encoding="utf-8", errors="replace").read().splitlines()
out = []
i = 0
pat_func = re.compile(r'^[0-9a-f]+ <([^>]+)>:')
pat_mov_w1 = re.compile(r'mov\s+w1, #(0x[0-9a-f]+|\d+)')
pat_mov_w3 = re.compile(r'mov\s+w3, #(0x[0-9a-f]+|\d+)')
pat_addr = re.compile(r'^\s+([0-9a-f]+):')
while i < len(lines):
    m = pat_func.match(lines[i])
    if m:
        func = m.group(1)
    m1 = pat_mov_w1.search(lines[i])
    if m1:
        cmd = int(m1.group(1), 0)
        if 900 <= cmd <= 1200:
            addr = pat_addr.match(lines[i])
            ln = None
            for j in range(i, min(i+14, len(lines))):
                m3 = pat_mov_w3.search(lines[j])
                if m3:
                    ln = int(m3.group(1), 0)
                    break
            out.append((func, cmd, ln, addr.group(1) if addr else "?"))
    i += 1
for f, c, l, a in out:
    print(f"{f:52s} cmd={c:5d} len={l if l is not None else '-'} @{a}")
