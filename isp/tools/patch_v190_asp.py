#!/usr/bin/env python3
"""v190: make the ASP feature path configurable instead of hard-off.

1) v186 stub (gf_algo_asp_load_templates_features @0x436d58) -> only when
   TA_ASP_STUB=1 (default: leave the real loader in place so its
   init_new_module + update_template_feature repair path can run).
2) v125 ASP switch force-off (*0x94333d=0) -> only when TA_ASP_OFF=1
   (default: keep ASP on so enroll computes + saves the features).
"""
import io, sys, re

P = sys.argv[1] if len(sys.argv) > 1 else r"D:\K50-Debian\src\ta_host_v100_presence.c"
s = io.open(P, encoding="utf-8").read()
orig = s

# --- 1) gate the v186 stub ---
old_stub = """	*(uint32_t *)(uintptr_t)(TA_BASE + 0x36d58) = 0xb900005f; /* str wzr,[x2] */
	*(uint32_t *)(uintptr_t)(TA_BASE + 0x36d5c) = 0x52800000; /* mov w0,#0 */
	*(uint32_t *)(uintptr_t)(TA_BASE + 0x36d60) = 0xd65f03c0; /* ret */
	fprintf(stderr, "[loader] v186: asp_template_features loader stubbed "
			"(fingerlist_add no longer aborts on missing ASP objects)\\n");"""
new_stub = """	if (getenv("TA_ASP_STUB")) {
		*(uint32_t *)(uintptr_t)(TA_BASE + 0x36d58) = 0xb900005f; /* str wzr,[x2] */
		*(uint32_t *)(uintptr_t)(TA_BASE + 0x36d5c) = 0x52800000; /* mov w0,#0 */
		*(uint32_t *)(uintptr_t)(TA_BASE + 0x36d60) = 0xd65f03c0; /* ret */
		fprintf(stderr, "[loader] v190: asp loader STUBBED (TA_ASP_STUB=1)\\n");
	} else {
		fprintf(stderr, "[loader] v190: asp loader left pristine "
				"(repair path enabled)\\n");
	}"""
assert s.count(old_stub) == 1, "stub site not unique"
s = s.replace(old_stub, new_stub)

# --- 2) gate the ASP-off at enroll start ---
old_off = """		{
			volatile uint32_t *asp_sw =
				(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54333d);
			uint32_t asp_before = *asp_sw;
			*asp_sw = 0;
			fprintf(stderr,
				"[enroll] ASP switch @0x94333d: %u -> 0 (forced off)\\n",
				asp_before);
		}"""
new_off = """		{
			volatile uint32_t *asp_sw =
				(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54333d);
			uint32_t asp_before = *asp_sw;
			if (getenv("TA_ASP_OFF")) {
				*asp_sw = 0;
				fprintf(stderr,
					"[enroll] ASP switch @0x94333d: %u -> 0 (TA_ASP_OFF=1)\\n",
					asp_before);
			} else {
				fprintf(stderr,
					"[enroll] ASP switch @0x94333d: %u (left as is, v190)\\n",
					asp_before);
			}
		}"""
assert s.count(old_off) == 1, "asp off site not unique"
s = s.replace(old_off, new_off)

# --- 3) gate the per-press re-assert ---
old_re = """			/* v125b: re-assert ASP OFF every press.  The only TA write to
			 * *0x94333d is =0 (gf_algo_init's error path), so it should
			 * already be 0, but re-assert in case the ENROLL path re-arms
			 * it. */
			*(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54333d) = 0;"""
new_re = """			/* v190: only clobber the ASP switch when explicitly asked. */
			if (getenv("TA_ASP_OFF"))
				*(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54333d) = 0;"""
assert s.count(old_re) == 1, "per-press site not unique"
s = s.replace(old_re, new_re)

# --- 4) post-finalize diag: report node fields + whether sidecar exists ---
old_diag = """			fprintf(stderr,
				"[enroll] pre-SAVE list head=%p count=%u slotptr=%p slotcnt=%u\\n","""
new_diag = """			{
				volatile uint32_t *asp_sw =
					(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54333d);
				fprintf(stderr,
					"[enroll] v190 ASP switch before SAVE = %u\\n",
					*asp_sw);
			}
			fprintf(stderr,
				"[enroll] pre-SAVE list head=%p count=%u slotptr=%p slotcnt=%u\\n","""
assert s.count(old_diag) == 1, "presave diag site not unique"
s = s.replace(old_diag, new_diag)

io.open(P, "w", encoding="utf-8", newline="").write(s)
print("patched bytes: %d -> %d" % (len(orig), len(s)))
