#!/usr/bin/env python3
"""v192: force gf_fingerlist_generate_finger_id (TA 0x41a108) to return a
fixed nonzero id, because the stubbed RNG hands back 0xFFFFFFFF and every
downstream artefact (ASP feature file name, node fid, SAVE fid) inherits it.

Patch bytes at TA+0x1a108:  mov w0, #ID ; ret
Controlled by env TA_FID_FIX (default 7; 0 disables)."""
import io, sys
P = sys.argv[1]
s = io.open(P, encoding="utf-8").read()

anchor = "\tload_ta(ta);\n"
assert s.count(anchor) >= 1, "load_ta anchor missing"

ins = """\tload_ta(ta);
\t{
\t\tconst char *e = getenv("TA_FID_FIX");
\t\tuint32_t fid = e ? (uint32_t)strtoul(e, NULL, 0) : 7u;
\t\tif (fid && fid != 0xffffffffu) {
\t\t\t*(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x1a108) = 0x52800000u | ((fid & 0xffffu) << 5);
\t\t\t*(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x1a10c) = 0xd65f03c0u;
\t\t\tfprintf(stderr, "[loader] v192 fid fix: generate_finger_id -> %u\\n", fid);
\t\t}
\t}
"""
s = s.replace(anchor, ins, 1)
io.open(P, "w", encoding="utf-8", newline="").write(s)
print("ok")
