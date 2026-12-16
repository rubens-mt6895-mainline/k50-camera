#!/usr/bin/env python3
"""v195: print the sensor geometry words the trustlet uses to size an image
read, plus chip type, so the CRC/length mismatch can be attributed."""
import sys

P = sys.argv[1] if len(sys.argv) > 1 else r"D:\K50-Debian\src\ta_host_v100_presence.c"
src = open(P, encoding="utf-8", errors="surrogateescape").read()

anchor = '''		fprintf(stderr,
			"[geo:%s] dummy_col@0x982746=%u col@0x94c454=%u extra_rows@0x982748=%u"'''

assert src.count(anchor) == 1
add = '''		fprintf(stderr,
			"[geo2:%s] @0x94c450(u64)=0x%016llx @0x94c468(u64)=0x%016llx"
			" @0x94c470(u64)=0x%016llx chip_type@0x94c4ad=%u"
			" @0x9827bc=%u @0x9827f8=%u\\n",
			tag,
			(unsigned long long)*(volatile uint64_t *)(uintptr_t)(TA_BASE + 0x54c450),
			(unsigned long long)*(volatile uint64_t *)(uintptr_t)(TA_BASE + 0x54c468),
			(unsigned long long)*(volatile uint64_t *)(uintptr_t)(TA_BASE + 0x54c470),
			*(volatile uint8_t *)(uintptr_t)(TA_BASE + 0x54c4ad),
			*(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x5827bc),
			*(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x5827f8));
''' + anchor
src = src.replace(anchor, add, 1)
open(P, "w", encoding="utf-8", errors="surrogateescape").write(src)
print("patched", P)
