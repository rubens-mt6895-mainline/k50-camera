#!/usr/bin/env python3
"""v187: put the sensor into MODE_IMAGE (6) at the start of every enroll press."""
import io, re, sys

PATH = "/mnt/d/K50-Debian/src/ta_host_v100_presence.c"
src = io.open(PATH, encoding="utf-8", errors="surrogateescape").read()

HELPER = r"""
/* v187: the vendor HAL keeps the sensor in MODE_IMAGE while it captures
 * enroll/authenticate frames ("set mode success, mode=MODE_IMAGE" in the
 * stock talog, with g_current_operation=OPERATION_AUTHENTICATE_IMAGE).  Our
 * enroll path only ever called set_mode(3) (FDT DOWN) for the old press
 * detection, so every template was stitched from key/ftd-mode frames --
 * consistent with the 6..14 image_quality scores the algo reports against a
 * 25 threshold.  TA_NO_IMG_MODE=1 reverts to the old behaviour. */
static void ensure_image_mode(const char *tag)
{
	typedef long (*hw_set_mode_t)(uint32_t mode);
	hw_set_mode_t hw_set_mode = (hw_set_mode_t)(uintptr_t)(TA_BASE + 0x2c990);
	uint32_t before = *(volatile uint32_t *)(TA_BASE + 0x58278c);
	long r = hw_set_mode(6);
	uint32_t after = *(volatile uint32_t *)(TA_BASE + 0x58278c);

	fprintf(stderr, "[enroll] %s: set_mode(6)=%ld chip_state %u -> %u\n",
		tag, r, before, after);
}

"""

if "static void ensure_image_mode(" not in src:
    anchor = "static uint32_t cap_probe("
    if anchor not in src:
        sys.exit("anchor cap_probe not found")
    src = src.replace(anchor, HELPER.lstrip("\n") + anchor, 1)
    print("helper inserted")
else:
    print("helper already present")

if 'ensure_image_mode("v187 pre-capture")' not in src:
    m = re.search(r"^([ \t]*)\*\(volatile uint32_t \*\)\(uintptr_t\)\(TA_BASE \+ 0x54333d\) = 0;\n", src, re.M)
    if not m:
        sys.exit("call anchor not found")
    ind = m.group(1)
    ins = (ind + "/* v187: capture must happen in MODE_IMAGE, not key/ftd */\n"
           + ind + 'if (!getenv("TA_NO_IMG_MODE"))\n'
           + ind + '\tensure_image_mode("v187 pre-capture");\n')
    src = src[:m.end()] + ins + src[m.end():]
    print("call inserted")
else:
    print("call already present")

io.open(PATH, "w", encoding="utf-8", errors="surrogateescape").write(src)
print("written")
