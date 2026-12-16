#!/usr/bin/env python3
"""param_audit.py — 枚举端口新增的 module_param 及其默认值（离线只读）。

用途：核实「新增参数默认值均保持原行为」这类边界声明时，把"参数 → 类型 → 默认值 →
声明行 → module_param 行"逐条列出来，供人工判定语义（工具本身不做语义判断）。

用法：
  ./tools/param_audit.py            # 表格
  ./tools/param_audit.py --md       # 生成 docs/PARAM_AUDIT_20261123.md
  ./tools/param_audit.py --csv
"""
import re
import sys
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CAM = os.path.join(ROOT, 'out/isp_port/drivers/media/platform/mtk-isp/'
                        'camsys/isp7_1/cam')
SRC = os.path.join(CAM, 'mtk_cam-raw.c')

DECL = re.compile(r'^\s*static\s+(?P<type>[A-Za-z_][\w \*]*?)\s+'
                  r'(?P<name>\w+)\s*(?:=\s*(?P<val>[^;]+))?;\s*(?:/\*|$)')
MPAR = re.compile(r'module_param(?P<cb>_cb|_array|_string)?\s*\(\s*(?P<name>\w+)')


def main():
    lines = open(SRC, encoding='utf-8', errors='replace').read().splitlines()
    decls = {}
    params = []
    for i, ln in enumerate(lines, 1):
        m = DECL.match(ln)
        if m and not ln.strip().startswith('static const'):
            decls.setdefault(m.group('name'), (m.group('val'), i))
        for m2 in MPAR.finditer(ln):
            params.append((m2.group('name'), i, m2.group('cb') or ''))

    rows = []
    for name, mline, kind in params:
        val, dline = decls.get(name, (None, None))
        raw = (val or '').strip()
        if raw == '':
            fmt, default = 'implicit', '0'
        else:
            fmt, default = 'explicit', raw
        rows.append(dict(name=name, kind=kind or 'param', where=dline,
                         mline=mline, fmt=fmt, default=default))

    mode = sys.argv[1] if len(sys.argv) > 1 else ''
    if mode == '--csv':
        for r in rows:
            print(','.join(str(r[k]) for k in
                           ('name', 'kind', 'default', 'fmt', 'where', 'mline')))
        return
    if mode == '--md':
        out = os.path.join(ROOT, 'docs/PARAM_AUDIT_20261123.md')
        with open(out, 'w', encoding='utf-8') as f:
            f.write('# 端口 module_param 清单（自动生成）\n\n')
            f.write('生成：`./tools/param_audit.py --md`\n\n')
            f.write('源：`out/isp_port/.../cam/mtk_cam-raw.c`\n\n')
            f.write('共 %d 个参数。`声明行` 是默认值所在行，`参数行` 是 module_param。\n\n'
                    % len(rows))
            f.write('| # | 参数 | 类型 | 默认值 | 声明行 | 参数行 |\n|---|---|---|---|---|---|\n')
            for i, r in enumerate(rows, 1):
                f.write('| %d | `%s` | %s | `%s` | %s | %s |\n'
                        % (i, r['name'], r['kind'], r['default'],
                           r['where'] or '-', r['mline']))
        print('wrote', out, '(%d params)' % len(rows))
        return
    print('%-28s %-8s %-14s %6s %6s' % ('PARAM', 'KIND', 'DEFAULT', 'DECL', 'MPARAM'))
    for r in rows:
        print('%-28s %-8s %-14s %6s %6s'
              % (r['name'], r['kind'], r['default'], r['where'] or '-', r['mline']))


if __name__ == '__main__':
    main()
