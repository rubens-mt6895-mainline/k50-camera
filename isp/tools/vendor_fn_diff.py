#!/usr/bin/env python3
"""Function-level diff: vendor OSS tree vs our port tree (isp7_1 cam driver).

Both trees are on disk, so instead of arguing from memory we can ask, for every
function that exists in both: is the body byte-identical (after stripping
comments/whitespace), or has the port changed it?

Usage:
  ./vendor_fn_diff.py mtk_cam-raw.c            # table: identical / modified
  ./vendor_fn_diff.py mtk_cam-raw.c stream_on # dump one function from both
  ./vendor_fn_diff.py --all                   # all files that exist in both
"""
import os
import re
import sys
import difflib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CAM = "drivers/media/platform/mtk-isp/camsys/isp7_1/cam"
VENDOR = os.path.join(ROOT, "isp_reverse", "dl", "xiaomi-rubens-s-oss", CAM)
PORT = os.path.join(ROOT, "out", "isp_port", CAM)

DEF = re.compile(r"^[A-Za-z_][\w \t\*]*?\b(\w+)\s*\([^;{}]*\)\s*$")
KW = {"if", "for", "while", "switch", "return", "sizeof", "do", "else"}


def strip_comments(src):
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    src = re.sub(r"//[^\n]*", "", src)
    return src


def functions(path):
    """name -> raw body text (inside the outermost braces).

    Handles signatures that span several lines (the MTK driver has plenty).
    """
    txt = strip_comments(open(path, encoding="utf-8", errors="replace").read())
    lines = txt.splitlines()
    out = {}
    i = 0
    while i < len(lines):
        head = lines[i]
        joined, j = head, i
        # join following lines while the parens are unbalanced
        while joined.count("(") > joined.count(")") and j + 1 < len(lines):
            j += 1
            joined += " " + lines[j].strip()
        m = DEF.match(joined)
        if m and m.group(1) not in KW:
            name = m.group(1)
            k = j
            while k < len(lines) and "{" not in lines[k]:
                k += 1
            if k < len(lines):
                depth, k2, buf = 0, k, []
                while k2 < len(lines):
                    buf.append(lines[k2])
                    depth += lines[k2].count("{") - lines[k2].count("}")
                    if depth == 0:
                        break
                    k2 += 1
                out.setdefault(name, "\n".join(buf))
                i = k2 + 1
                continue
        i += 1
    return out


def norm(body):
    body = re.sub(r"\s+", " ", body)
    body = re.sub(r"\s*([{}();,=<>+\-*/&|!?:])\s*", r"\1", body)
    return body.strip()


def compare(fname):
    vp, pp = os.path.join(VENDOR, fname), os.path.join(PORT, fname)
    if not (os.path.exists(vp) and os.path.exists(pp)):
        return []
    v, p = functions(vp), functions(pp)
    rows = []
    for name in sorted(set(v) & set(p)):
        same = norm(v[name]) == norm(p[name])
        rows.append((name, same, v[name], p[name]))
    return rows


def show(fname, name):
    v = functions(os.path.join(VENDOR, fname))
    p = functions(os.path.join(PORT, fname))
    if name not in v or name not in p:
        print("missing in one tree: vendor=%s port=%s" % (name in v, name in p))
        return
    d = list(difflib.unified_diff(v[name].splitlines(), p[name].splitlines(),
                                 "vendor/" + name, "port/" + name, lineterm="",
                                 n=2))
    print("\n".join(d[:200]) or "(identical)")


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if "--all" in sys.argv:
        files = sorted(set(os.listdir(VENDOR)) & set(os.listdir(PORT)))
        files = [f for f in files if f.endswith((".c", ".h"))]
    else:
        files = [args[0]] if args else ["mtk_cam-raw.c"]
    if len(args) == 2:
        show(args[0], args[1])
        return
    total = same_n = 0
    for f in files:
        rows = compare(f)
        if not rows:
            continue
        same = [r for r in rows if r[1]]
        diff = [r for r in rows if not r[1]]
        total += len(rows)
        same_n += len(same)
        print("%-24s functions in both: %-4d identical: %-4d modified: %d"
              % (f, len(rows), len(same), len(diff)))
        for name, _, _, _ in diff:
            print("    modified: %s" % name)
    print()
    print("TOTAL %d functions, %d identical (%.1f%%), %d modified"
          % (total, same_n, 100.0 * same_n / total if total else 0, total - same_n))


if __name__ == "__main__":
    main()
