#!/usr/bin/env python3
"""v198: align TA length with the real 35-column read by setting the
      chicago dummy-column globals (0x94c474 / 0x94c478, mirrored to 0x982746)."""
import sys

p = sys.argv[1] if len(sys.argv) > 1 else "src/ta_host_v100_presence.c"
src = open(p, encoding="utf-8", errors="surrogateescape").read()

if "TA_DUMMY_COL" in src:
    print("already patched")
    sys.exit(0)

anchor = "    load_ta(ta);"
if anchor not in src:
    print("anchor load_ta not found", file=sys.stderr); sys.exit(2)

block = '''    load_ta(ta);
    {
        const char *e = getenv("TA_DUMMY_COL");
        if (e) {
            unsigned v = (unsigned)strtoul(e, NULL, 0);
            volatile uint32_t *a = (volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c474);
            volatile uint32_t *b = (volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c478);
            volatile uint32_t *c = (volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c480);
            uint32_t o1 = *a, o2 = *b, o3 = *c;
            *a = v; *b = v; *c = v;
            printf("[geo] v198 dummy_col: 0x94c474 %u->%u  0x94c478 %u->%u  0x94c480 %u->%u\\n",
                   o1, *a, o2, *b, o3, *c);
            fflush(stdout);
        }
    }
'''

src = src.replace(anchor, block, 1)
open(p, "w", encoding="utf-8", errors="surrogateescape").write(src)
print("patched", p)
