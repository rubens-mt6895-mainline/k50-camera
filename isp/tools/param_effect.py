#!/usr/bin/env python3
"""param_effect.py — 列出每个非中性默认值 module_param 的全部引用点（离线只读）。

配合 `tools/param_audit.py`：audit 只给"参数 → 默认值"，本工具补"参数 → 用在哪"，
供人工逐条裁决「默认值是否等价厂商/上游行为」。

用法：
  ./tools/param_effect.py                 # 全部非中性参数
  ./tools/param_effect.py p_mod6 p_swpass1  # 指定参数
  ./tools/param_effect.py --md            # 生成 docs/PARAM_EFFECT_20261123.md
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, 'out/isp_port/drivers/media/platform/mtk-isp/'
                        'camsys/isp7_1/cam/mtk_cam-raw.c')
NEUTRAL = {'0', '-1', 'false', 'NULL', ''}


def audit_rows():
    out = subprocess.run([os.path.join(ROOT, 'tools/param_audit.py')],
                         capture_output=True, text=True).stdout.splitlines()[1:]
    rows = []
    for ln in out:
        f = ln.split()
        if len(f) >= 3:
            rows.append((f[0], f[2], f[3], f[4]))
    return rows


def decl_lines():
    """参数名 -> (声明行, module_param 行)，用于跳过。"""
    skip = {}
    for name, _d, _fmt, _w in audit_rows():
        skip.setdefault(name, set())
        for m in re.finditer(r'\b%s\b' % re.escape(name),
                             open(SRC, encoding='utf-8', errors='replace').read()):
            pass
    return skip


def refs(name):
    out = subprocess.run(['grep', '-n', '-w', name, SRC],
                         capture_output=True, text=True).stdout.splitlines()
    rows = []
    for ln in out:
        try:
            num, text = ln.split(':', 1)
        except ValueError:
            continue
        t = text.strip()
        if t.startswith('module_param') or re.match(
                r'^\s*static\s+\w[\w \*]*\s+%s\s*[;=]' % re.escape(name), t):
            continue
        kind = 'cond' if re.search(r'\b(if|while|\?)\b|&&|\|\|', t) else 'use'
        if re.search(r'\b%s\s*=[^=]' % re.escape(name), t):
            kind = 'write'
        rows.append((int(num), kind, t))
    return rows


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    rows = audit_rows()
    targets = [(n, d) for n, d, _f, _w in rows if n in args] if args else \
              [(n, d) for n, d, f, _w in rows if d not in NEUTRAL]
    md = '--md' in sys.argv
    L = ['# 非中性参数引用点（自动生成）', '',
         '生成：`./tools/param_effect.py --md`。每个参数列出源码里除声明/参数行之外的全部引用。', '']
    for name, default in sorted(targets):
        r = refs(name)
        head = '### `%s` = `%s`（%d 处引用）' % (name, default, len(r))
        if md:
            L.append(head)
            L.append('')
            for num, kind, t in r:
                L.append('- `%d` [%s] `%s`' % (num, kind, t[:200]))
            L.append('')
        else:
            print(head)
            for num, kind, t in r:
                print('  %5d [%-5s] %s' % (num, kind, t[:150]))
    if md:
        dst = os.path.join(ROOT, 'docs/PARAM_EFFECT_20261123.md')
        open(dst, 'w', encoding='utf-8').write('\n'.join(L))
        print('wrote', dst, '(%d params)' % len(targets))


if __name__ == '__main__':
    main()
