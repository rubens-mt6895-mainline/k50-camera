#!/usr/bin/env python3
"""v194: extend the config dump with the image-geometry globals used by
gf_milan_get_image (0x425e58) so the expected SPI length per mode is visible:
  len = (dummy_col + sensor.col + extra_rows*(dummy_col + sensor.col))
        * bits * 3/2 + 4
  0x982746 dummy_col, 0x94c454 sensor.col, 0x982748 extra_rows,
  0x9827bc bits(or planes), 0x982780 last length, 0x982790 mode."""
import sys

P = sys.argv[1] if len(sys.argv) > 1 else r"D:\K50-Debian\src\ta_host_v100_presence.c"
src = open(P, encoding="utf-8", errors="surrogateescape").read()

anchor = '''	for (i = 0; i < 108; i += 6)
		fprintf(stderr,
			"[cfg:%s] +%03x: %08x %08x %08x %08x %08x %08x\\n",
			tag, i * 4, c[i], c[i + 1], c[i + 2], c[i + 3],
			c[i + 4], c[i + 5]);
'''
assert src.count(anchor) == 1

add = anchor + '''
	{
		uint32_t dummy = *(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x582746);
		uint32_t col = *(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54c454);
		uint32_t extra = *(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x582748);
		uint32_t bits = *(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x5827bc);
		uint32_t last = *(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x582780);
		uint32_t mode = *(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x582790);
		uint64_t rows = (uint64_t)dummy + col + (uint64_t)extra * (dummy + col);
		uint64_t want = rows * bits * 3 / 2 + 4;

		fprintf(stderr,
			"[geo:%s] dummy_col@0x982746=%u col@0x94c454=%u extra_rows@0x982748=%u"
			" bits@0x9827bc=%u -> expected_len=%llu (last_len=%u mode=%u)\\n",
			tag, dummy, col, extra, bits,
			(unsigned long long)want, last, mode);
	}
'''
src = src.replace(anchor, add, 1)
open(P, "w", encoding="utf-8", errors="surrogateescape").write(src)
print("patched", P)
