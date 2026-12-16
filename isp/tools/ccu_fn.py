#!/usr/bin/env python3
"""ccu_fn.py — 离线查看 lib3a.ccu 固件里某个函数的反汇编 + DWARF 局部变量 + rodata 串。

不连设备、不改任何东西。用法：

  tools/ccu_fn.py camsys_cq_done_handle        # 反汇编 + DWARF 局部变量
  tools/ccu_fn.py --struct ccu_msg             # 打印 DWARF 结构体布局
  tools/ccu_fn.py --globals                    # 打印带绝对地址的全局变量
  tools/ccu_fn.py --list msg                   # 列出名字含 msg 的符号

依赖：readelf（binutils，宿主自带即可，不需要 riscv 工具链，因为 ELF 可直接读）。
反汇编来自预先 dump 的 isp_reverse/fw/lib3a.ccu.asm；DWARF 现场调 readelf。
"""
import argparse
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FW = os.path.join(ROOT, "isp_reverse", "fw")
ELF = os.path.join(FW, "lib3a.ccu.rvc.elf")
ASM = os.path.join(FW, "lib3a.ccu.asm")
INFO_CACHE = "/tmp/ccu_info.txt"


def dwarf_info():
    if not os.path.exists(INFO_CACHE) or \
            os.path.getmtime(INFO_CACHE) < os.path.getmtime(ELF):
        with open(INFO_CACHE, "w") as f:
            subprocess.run(["readelf", "--debug-dump=info", ELF],
                           stdout=f, check=True)
    return open(INFO_CACHE, encoding="utf-8", errors="replace").read()


def asm_function(name):
    txt = open(ASM, encoding="utf-8", errors="replace").read()
    pat = re.compile(r"^[0-9a-f]{8} <%s>:\n(.*?)(?=^[0-9a-f]{8} <)" % re.escape(name),
                     re.M | re.S)
    m = pat.search(txt)
    return m.group(0) if m else None


def dwarf_block(text, name):
    """返回 DW_AT_name == name 之后到下一个同级别条目的 DWARF 片段。"""
    lines = text.splitlines()
    out, keep = [], False
    depth = None
    for ln in lines:
        m = re.match(r"^ <(\d+)><([0-9a-f]+)>", ln)
        if m:
            if keep and depth is not None and int(m.group(1)) <= depth:
                break
            if not keep and ("DW_AT_name" in ln or True):
                pass
        if "DW_AT_name" in ln and name in ln:
            keep = True
            depth = None
            # 往回找本条目的层级
            for back in reversed(out):
                mm = re.match(r"^ <(\d+)><", back)
                if mm:
                    depth = int(mm.group(1))
                    break
        if keep:
            out.append(ln)
    return "\n".join(out)


def struct_layout(text, sname):
    """打印结构体成员的 偏移/大小/名字。"""
    lines = text.splitlines()
    i = 0
    while i < len(lines):
        if "DW_AT_name" in lines[i] and (": %s" % sname) in lines[i]:
            # 收集到本结构体结束
            j = i
            body = []
            while j < len(lines):
                body.append(lines[j])
                if re.match(r"^ <3><", lines[j + 1] if j + 1 < len(lines) else ""):
                    j += 1
                    continue
                j += 1
                if len(body) > 400:
                    break
            print("\n".join(body))
            return True
        i += 1
    return False


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("name", nargs="?")
    ap.add_argument("--struct", metavar="NAME")
    ap.add_argument("--globals", action="store_true")
    ap.add_argument("--list", metavar="SUBSTR")
    a = ap.parse_args()

    if a.struct:
        info = dwarf_info()
        if not struct_layout(info, a.struct):
            sys.exit("struct %s not found" % a.struct)
        return

    if a.globals:
        info = dwarf_info()
        cur = None
        for ln in info.splitlines():
            m = re.search(r"DW_AT_name\s*: \(indirect string, offset: [^)]*\): (\S+)", ln)
            if m:
                cur = m.group(1)
            if "DW_OP_addr" in ln and cur:
                print("%-28s %s" % (cur, ln.split("DW_OP_addr:")[-1].strip()))
        return

    if a.list:
        info = dwarf_info()
        names = set()
        for ln in info.splitlines():
            m = re.search(r"\): (\S+)$", ln.strip())
            if m and a.list in m.group(1):
                names.add(m.group(1))
        print("\n".join(sorted(names)))
        return

    if not a.name:
        ap.print_help()
        return

    body = asm_function(a.name)
    if body:
        print("======== asm: %s ========" % a.name)
        print(body)
    else:
        print("(no asm block found for %s)" % a.name)

    info = dwarf_info()
    blk = dwarf_block(info, a.name)
    if blk:
        print("======== DWARF: %s ========" % a.name)
        print(blk)


if __name__ == "__main__":
    main()
