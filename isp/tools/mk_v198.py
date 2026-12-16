import sys
p = 'src/ta_host_v100_presence.c'
s = open(p, encoding='utf-8', errors='surrogateescape').read()
if 'TA_DUMMY_COL' in s:
    print('already')
    sys.exit(0)
anchor = '\tload_ta(ta);\n'
assert anchor in s
block = (
    anchor
    + '\t{\n'
    + '\t\tconst char *e = getenv("TA_DUMMY_COL");\n'
    + '\t\tif (e) {\n'
    + '\t\t\tunsigned v = (unsigned)strtoul(e, NULL, 0);\n'
    + '\t\t\tvolatile uint32_t *a = (volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c474);\n'
    + '\t\t\tvolatile uint32_t *b = (volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c478);\n'
    + '\t\t\tvolatile uint32_t *c = (volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c480);\n'
    + '\t\t\tuint32_t o1 = *a, o2 = *b, o3 = *c;\n'
    + '\t\t\t*a = v; *b = v; *c = v;\n'
    + '\t\t\tfprintf(stderr, "[geo] v198 dummy_col: 0x94c474 %u->%u 0x94c478 %u->%u 0x94c480 %u->%u\\n", o1, *a, o2, *b, o3, *c);\n'
    + '\t\t}\n'
    + '\t}\n'
)
s = s.replace(anchor, block, 1)
open(p, 'w', encoding='utf-8', errors='surrogateescape').write(s)
print('patched')
