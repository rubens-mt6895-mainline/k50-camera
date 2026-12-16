#!/usr/bin/env python3
"""v193: dump the trustlet's g_config (0x943190, 0x1b0 bytes) after INIT(1001)
so the image-geometry fields can be compared with the stock values."""
import sys

P = sys.argv[1] if len(sys.argv) > 1 else r"D:\K50-Debian\src\ta_host_v100_presence.c"
src = open(P, encoding="utf-8", errors="surrogateescape").read()

FUNC = r'''
/* v193: dump g_config so image geometry / thresholds are visible. */
static void dump_ta_cfg(const char *tag)
{
	const volatile uint32_t *c =
		(const volatile uint32_t *)(uintptr_t)(TA_BASE + 0x543190);
	unsigned i;

	fprintf(stderr, "[cfg:%s] g_config@0x943190 (108 words)\n", tag);
	for (i = 0; i < 108; i += 6)
		fprintf(stderr,
			"[cfg:%s] +%03x: %08x %08x %08x %08x %08x %08x\n",
			tag, i * 4, c[i], c[i + 1], c[i + 2], c[i + 3],
			c[i + 4], c[i + 5]);
}

static void seed_finger_slots(const char *tag)
'''

assert src.count("static void seed_finger_slots(const char *tag)\n") == 1
src = src.replace("static void seed_finger_slots(const char *tag)\n", FUNC.lstrip("\n"), 1)

anchor = '''		*(uint32_t *)cmdbuf = 1001; ta_invoke(req, cmdbuf, sizeof(cmdbuf));
		fprintf(stderr, "[enroll] INIT   status=%u\\n", *(uint32_t *)req);
'''
assert src.count(anchor) == 1, src.count(anchor)
src = src.replace(anchor, anchor + '\t\tif (getenv("TA_CFG_DUMP"))\n\t\t\tdump_ta_cfg("enroll");\n', 1)

open(P, "w", encoding="utf-8", errors="surrogateescape").write(src)
print("patched", P)
