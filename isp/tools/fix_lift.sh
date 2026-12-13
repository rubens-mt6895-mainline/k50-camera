#!/bin/bash
# fix_lift.sh -- 修复 presence_wait_lift 中途重构的签名不一致
# 1) 函数体内未定义的 cmdbuf_dummy/cbsize_dummy -> 用函数参数 cmdbuf/cbsize
# 2) 5 个旧 4 参调用点 -> 新 6 参（补 cmdbuf, sizeof(cmdbuf)）
set -eu
F=/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/src/ta_host.c
cp "$F" "$F.pre_liftfix"
python3 - "$F" <<'PYEOF'
import re, sys
p = sys.argv[1]
s = open(p).read()

a, b = s.count('cmdbuf_dummy'), s.count('cbsize_dummy')
s = s.replace('cmdbuf_dummy', 'cmdbuf').replace('cbsize_dummy', 'cbsize')
print(f"body: cmdbuf_dummy x{a} -> cmdbuf, cbsize_dummy x{b} -> cbsize")

pat = re.compile(r'presence_wait_lift\(req,\s*irqbuf,\s*sizeof\(irqbuf\),\s*([^()]+?)\)')
def sub(m):
    arg = m.group(1).strip()
    ind = ' ' * 0
    return ('presence_wait_lift(req, cmdbuf, sizeof(cmdbuf), '
            f'irqbuf, sizeof(irqbuf), {arg})')
s, n = pat.subn(sub, s)
print(f"call-sites rewritten: {n}")
open(p, 'w').write(s)
PYEOF
echo "=== all presence_wait_lift refs ==="
grep -n 'presence_wait_lift' "$F"
echo "=== remaining 4-arg calls (expect none) ==="
grep -n 'presence_wait_lift(req, irqbuf' "$F" || echo none
echo "=== remaining _dummy (expect none) ==="
grep -n '_dummy' "$F" || echo none
