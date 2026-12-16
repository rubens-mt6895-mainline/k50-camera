import re, sys
p = 'src/ta_host_v100_presence.c'
s = open(p).read()

anchor = 'static void dump_ta_cfg(const char *tag)'
add = '''static void dump_chip_id(const char *tag)
{
    if (!getenv("TA_CHIP_ID")) return;
    uint32_t v = *(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x5827c8);
    printf("[chipid:%s] *0x9827c8 = 0x%08x  (>>8 = 0x%x)  *0x9827c4=0x%08x\\n",
           tag, v, v >> 8, *(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x5827c4));
    fflush(stdout);
}

'''
assert anchor in s
s = s.replace(anchor, add + anchor, 1)

# call it right after INIT(1001) in enroll path
anchor2 = 'seed_finger_slots("enroll");'
assert anchor2 in s
s = s.replace(anchor2, 'dump_chip_id("enroll");\n    ' + anchor2, 1)

open(p, 'w').write(s)
print('patched')
