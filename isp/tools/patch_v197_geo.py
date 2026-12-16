#!/usr/bin/env python3
"""v197: apply the TA_COL/TA_ROW override AFTER INIT(1001), because INIT is
what fills g_sensor geometry from chip_type.  Also report the geometry."""
import io
import sys

SRC = "/mnt/d/K50-Debian/src/ta_host_v100_presence.c"

helper = """
/* v197: g_sensor geometry lives at 0x94c450 (row) / 0x94c454 (col) and is
 * filled by INIT(1001) from chip_type.  Overriding it at load time is
 * useless (the field is still 0), so apply it right after INIT. */
static void apply_geo_override(const char *tag)
{
	const char *c = getenv("TA_COL");
	const char *r = getenv("TA_ROW");
	uint32_t col, row;

	if (c && *c) {
		col = (uint32_t)strtoul(c, NULL, 0);
		*(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c454) = col;
	}
	if (r && *r) {
		row = (uint32_t)strtoul(r, NULL, 0);
		*(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c450) = row;
	}
	fprintf(stderr, "[geo:%s] row@0x94c450=%u col@0x94c454=%u (TA_COL=%s TA_ROW=%s)\\n",
		tag,
		*(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c450),
		*(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c454),
		c ? c : "-", r ? r : "-");
}
"""

anchor = "static void seed_finger_slots(const char *tag)"

enroll_anchor = """		fprintf(stderr, "[enroll] INIT   status=%u\\n", *(uint32_t *)req);
"""
enroll_new = """		fprintf(stderr, "[enroll] INIT   status=%u\\n", *(uint32_t *)req);
		apply_geo_override("enroll");
"""

with io.open(SRC, "r", encoding="utf-8", errors="surrogateescape") as f:
    text = f.read()

if "apply_geo_override" in text:
    print("already patched")
    sys.exit(0)

if text.count(anchor) != 1:
    print("helper anchor count = %d" % text.count(anchor))
    sys.exit(1)
text = text.replace(anchor, helper.strip() + "\n\n" + anchor, 1)

if text.count(enroll_anchor) != 1:
    print("enroll anchor count = %d" % text.count(enroll_anchor))
    sys.exit(1)
text = text.replace(enroll_anchor, enroll_new, 1)

with io.open(SRC, "w", encoding="utf-8", errors="surrogateescape") as f:
    f.write(text)
print("patched v197")
