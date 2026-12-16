#!/usr/bin/env python3
"""libccd_map.py — 从 libccd.so 反汇编里还原「谁在组装 CQ」：compose 调用顺序、
每个 config_*_branch 的 append/chunk 计数与用到的模块 ops、33 个模块的基址窗口。

用法： python3 tools/libccd_map.py [--md docs/LIBCCD_COMPOSER_MAP_20261123.md]
离线只读。
"""
import os, re, sys, struct, collections

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "isp_reverse/tools_proto/out")
ASM = os.path.join(OUT, "libccd.asm")
SYM = os.path.join(OUT, "libccd.dynsym.txt")
SO = os.path.join(OUT, "libccd.android.so")
DOC = os.path.join(ROOT, "docs/ISP_MTK_CCD_REVERSE.md")

TEXT_LO, TEXT_HI = 0x17000, 0x59000


def symbols():
    d = {}
    for ln in open(SYM, errors="replace"):
        f = ln.split()
        if len(f) >= 8 and f[3] == "FUNC" and f[4] == "GLOBAL" and f[1] != "0" * 16:
            d[int(f[1], 16)] = (f[7].split("@")[0], int(f[2]))
    return d


def rows():
    out = []
    for ln in open(ASM, errors="replace"):
        m = re.match(r"\s+([0-9a-f]+):\t", ln)
        if m:
            out.append((int(m.group(1), 16), ln))
    return out


def calls(R, a, s):
    c = collections.Counter()
    for ad, ln in R:
        if a <= ad < a + s:
            m = re.search(r"\bbl\s+[0-9a-f]+\s*<(\w+)(?:@plt)?>", ln)
            if m:
                c[m.group(1)] += 1
    return c


def modules():
    """33 个模块的基址窗口：name -> [offsets]"""
    t = open(DOC, encoding="utf-8").read()
    i, j = t.index("_CRP_base_arr"), t.index("### 4.6", t.index("_CRP_base_arr"))
    mods, cur = collections.OrderedDict(), None
    for ln in t[i:j].splitlines():
        m = re.match(r"^_(\w+)_base_arr\s*\((\d+)\)(.*)$", ln)
        if m:
            cur = m.group(1)
            mods[cur] = [int(x, 16) for x in re.findall(r"0x([0-9a-f]+)", m.group(3).split(";")[0])]
        elif cur and re.match(r"^\s+0x", ln):
            mods[cur] += [int(x, 16) for x in re.findall(r"0x([0-9a-f]+)", ln.split(";")[0])]
    return mods


def ops_structs(S, R, data):
    """raw_serviced_*_ops 访问器 -> rodata 结构地址与其中指针数"""
    out = {}
    for a, (n, s) in sorted(S.items()):
        if not (n.startswith("raw_serviced_") and n.endswith("_ops")):
            continue
        body = [ln for ad, ln in R if a <= ad < a + s]
        if len(body) < 2:
            continue
        m1 = re.search(r"adrp\s+x0,\s*([0-9a-f]+)", body[0])
        m2 = re.search(r"add\s+x0,\s*x0,\s*#(0x[0-9a-f]+|\d+)", body[1])
        if not (m1 and m2):
            continue
        ptr = int(m1.group(1), 16) + int(m2.group(1), 0)
        words = struct.unpack_from("<8Q", data, ptr)
        nptr = sum(1 for w in words if TEXT_LO <= w < TEXT_HI)
        out[n] = (ptr, nptr)
    return out


def main():
    S = symbols()
    R = rows()
    data = open(SO, "rb").read()
    mods = modules()
    ops = ops_structs(S, R, data)

    # camsys_raw_compose 的调用顺序
    ca = [a for a, (n, _) in S.items() if n == "camsys_raw_compose"][0]
    cs = S[ca][1]
    order = []
    for ad, ln in R:
        if ca <= ad < ca + cs:
            m = re.search(r"\bbl\s+[0-9a-f]+\s*<(\w+)(?:@plt)?>", ln)
            if m and m.group(1) not in ("__android_log_print", "__stack_chk_fail"):
                order.append(m.group(1))

    wanted = [n for a, (n, s) in sorted(S.items())
              if n.startswith("config_") or n.startswith("raw_servant") or n.startswith("assure_")]
    branch_names = wanted
    addr_of = {n: a for a, (n, s) in S.items()}

    lines = []
    lines.append("## 1. camsys_raw_compose 的调用顺序（libccd 侧权威装配序）\n")
    for i, n in enumerate(order, 1):
        lines.append("%2d. `%s`" % (i, n))
    lines.append("\n## 2. 每个 branch 的 append/chunk 计数与用到的模块 ops\n")
    lines.append("| branch | 大小 | raw_servant_append | cq_request_chunk | 用到的模块 ops |")
    lines.append("|---|---|---|---|---|")
    tot_app = tot_chunk = 0
    for n in branch_names:
        if n not in addr_of:
            continue
        a = addr_of[n]
        s = S[a][1]
        c = calls(R, a, s)
        app = c["raw_servant_append"]
        ch = c["cq_request_chunk"]
        tot_app += app
        tot_chunk += ch
        opsl = ",".join(sorted(k[len("raw_serviced_"):-len("_ops")] for k in c
                               if k.startswith("raw_serviced_")))
        lines.append("| `%s` | %d B | %d | %d | %s |" % (n, s, app, ch, opsl or "—"))
    lines.append("| **合计（显式）** | | **%d** | **%d** | 观测到的厂商描述符 = 148 |" % (tot_app, tot_chunk))

    lines.append("\n## 3. 模块 → ops 访问器 → rodata 结构与窗口\n")
    lines.append("| 模块 | 基址窗口数 | 窗口 | raw_serviced_*_ops | 结构地址 | 函数指针数 |")
    lines.append("|---|---|---|---|---|---|")
    ops_by_mod = {}
    for k in ops:
        ops_by_mod[k[len("raw_serviced_"):-len("_ops")].lower()] = ops[k]
    for m, offs in mods.items():
        key = m.lower()
        o = ops_by_mod.get(key)
        lines.append("| %s | %d | %s | %s | %s | %s |"
                     % (m, len(offs), " ".join("0x%x" % x for x in offs[:5]) + ("…" if len(offs) > 5 else ""),
                        ("`%s`" % o[0]) if False else ("`raw_serviced_%s_ops`" % key if o else "—"),
                        ("0x%08x" % o[0]) if o else "—", o[1] if o else "—"))
    text = "\n".join(lines) + "\n"
    if "--md" in sys.argv:
        dst = os.path.join(ROOT, sys.argv[sys.argv.index("--md") + 1])
        open(dst, "w", encoding="utf-8").write(text)
        print("wrote", dst)
    else:
        print(text)


if __name__ == "__main__":
    main()
