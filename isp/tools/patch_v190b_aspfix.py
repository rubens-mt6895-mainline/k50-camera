#!/usr/bin/env python3
"""v190b: add TA_ASPFIX hook to the auth path -- after bringup_chain (which
loads every finger_<gid>_*.so into the list), call the TA's own
  gf_algo_asp_init_new_module(fid, gid)      @0x4356f8
  gf_algo_asp_update_template_feature(fid,gid) @0x435898
so it computes the ASP template features from the stored templates and
writes asp_template_features_<gid>_<fid>.so.  No press needed.
"""
import io, sys
P = sys.argv[1]
s = io.open(P, encoding="utf-8").read()

anchor = """		bringup_chain(req, cmdbuf, sizeof(cmdbuf));

		memset(buf, 0, sizeof(buf));

		/* v148:"""
assert s.count(anchor) == 1, "anchor not unique"

block = """		bringup_chain(req, cmdbuf, sizeof(cmdbuf));

		/* v190b: TA_ASPFIX=<fid> [TA_ASPFIX_GID=<gid>] -- force the TA to
		 * build and persist asp_template_features_<gid>_<fid>.so from the
		 * templates it just loaded.  No press required. */
		if (getenv("TA_ASPFIX")) {
			uint32_t gid = getenv("TA_ASPFIX_GID")
				? (uint32_t)strtoul(getenv("TA_ASPFIX_GID"), NULL, 0) : 0;
			uint32_t fid = (uint32_t)strtoul(getenv("TA_ASPFIX"), NULL, 0);
			uint8_t fb1[16], fb2[16];

			memset(fb1, 0, sizeof(fb1));
			memset(fb2, 0, sizeof(fb2));
			*(volatile uint32_t *)(uintptr_t)(TA_BASE + 0x54333d) = 1;
			fprintf(stderr, "[aspfix] gid=%u fid=%u asp_switch=1\\n", gid, fid);
			if (sigsetjmp(g_segv_jmp, 1) == 0) {
				long r1;
				g_segv_armed = 1;
				r1 = ((long (*)(uint32_t, uint32_t))
				      (uintptr_t)(TA_BASE + 0x356f8))(fid, gid);
				g_segv_armed = 0;
				fprintf(stderr, "[aspfix] init_new_module -> %ld\\n", r1);
			} else {
				fprintf(stderr, "[aspfix] SEGV in init_new_module\\n");
			}
			if (sigsetjmp(g_segv_jmp, 1) == 0) {
				long r2;
				g_segv_armed = 1;
				r2 = ((long (*)(uint32_t, uint32_t, void *, void *,
						long, long, long, long))
				      (uintptr_t)(TA_BASE + 0x35898))(fid, gid,
					fb1, fb2, 0, 0, 0, 0);
				g_segv_armed = 0;
				fprintf(stderr, "[aspfix] update_template_feature -> %ld\\n", r2);
			} else {
				fprintf(stderr, "[aspfix] SEGV in update_template_feature\\n");
			}
			exit(0);
		}

		memset(buf, 0, sizeof(buf));

		/* v148:"""

s = s.replace(anchor, block)
io.open(P, "w", encoding="utf-8", newline="").write(s)
print("ok")
