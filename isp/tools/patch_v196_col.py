#!/usr/bin/env python3
"""v196: allow overriding the TA's sensor column count (TA_COL) so the
image buffer matches what the sensor actually streams."""
import io
import sys

SRC = "/mnt/d/K50-Debian/src/ta_host_v100_presence.c"

marker = """			fprintf(stderr, "[loader] v192 fid fix: generate_finger_id -> %u\\n", fid);
		}
	}
"""

addition = """			fprintf(stderr, "[loader] v192 fid fix: generate_finger_id -> %u\\n", fid);
		}
	}
	{
		const char *c = getenv("TA_COL");
		if (c && *c) {
			uint32_t col = (uint32_t)strtoul(c, NULL, 0);
			uint32_t old = *(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c454);
			*(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c454) = col;
			fprintf(stderr, "[loader] v196 col@0x94c454 %u -> %u\\n", old, col);
		}
	}
	{
		const char *r = getenv("TA_ROW");
		if (r && *r) {
			uint32_t row = (uint32_t)strtoul(r, NULL, 0);
			uint32_t old = *(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c450);
			*(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c450) = row;
			fprintf(stderr, "[loader] v196 row@0x94c450 %u -> %u\\n", old, row);
		}
	}
"""

with io.open(SRC, "r", encoding="utf-8", errors="surrogateescape") as f:
    text = f.read()

if "v196 col@0x94c454" in text:
    print("already patched")
    sys.exit(0)

n = text.count(marker)
if n != 1:
    print("marker count = %d, abort" % n)
    sys.exit(1)

text = text.replace(marker, addition)
with io.open(SRC, "w", encoding="utf-8", errors="surrogateescape") as f:
    f.write(text)
print("patched v196")
