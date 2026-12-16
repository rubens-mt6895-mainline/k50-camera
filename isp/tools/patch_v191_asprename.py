#!/usr/bin/env python3
"""v191: the TA's ASP feature save uses fid = 0xffffffff when the finger is
being enrolled (the enroll API is called with fid=-1).  The bytes are correct,
only the file name is wrong, so after finalize rename
    asp_template_{features,score}_<gid>_-1.so
to  asp_template_{features,score}_<gid>_<realfid>.so
"""
import io, sys
P = sys.argv[1]
s = io.open(P, encoding="utf-8").read()

anchor = """				memset(cmdbuf, 0, sizeof(cmdbuf));
				memset(req, 0, sizeof(req));
				*(uint32_t *)(req + 8) = 1;
				*(uint32_t *)cmdbuf = 1012;"""
assert s.count(anchor) == 1, "anchor not unique"

new = """				if (getenv("TA_ASP_RENAME")) {
					char pa[256], pb[256];
					const char *kinds[2] = { "features", "score" };
					int kk;

					for (kk = 0; kk < 2; kk++) {
						snprintf(pa, sizeof(pa),
							"/var/lib/goodixta/asp_template_%s_%u_-1.so",
							kinds[kk], gid);
						snprintf(pb, sizeof(pb),
							"/var/lib/goodixta/asp_template_%s_%u_%u.so",
							kinds[kk], gid, nfid);
						if (rename(pa, pb) == 0)
							fprintf(stderr,
								"[enroll] v191 renamed %s -> %s\\n",
								pa, pb);
						else
							fprintf(stderr,
								"[enroll] v191 rename miss: %s\\n", pa);
					}
				}
				memset(cmdbuf, 0, sizeof(cmdbuf));
				memset(req, 0, sizeof(req));
				*(uint32_t *)(req + 8) = 1;
				*(uint32_t *)cmdbuf = 1012;"""
s = s.replace(anchor, new)
io.open(P, "w", encoding="utf-8", newline="").write(s)
print("ok")
