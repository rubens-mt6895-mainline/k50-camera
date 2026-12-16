#!/usr/bin/env python3
"""v91: extend TA_PADLEN to the direct ta_invoke() call sites.

The vendor CA rejects short command messages (returns GF_ERROR_BAD_PARAMS,
errno=1003) -- the effective minimum is above 0x6c.  TA_PADLEN already pads
the invoke_cmd() wrapper; here we pad the call sites that bypass it (SAVE,
AUTHENTICATE, SET_ACTIVE_GROUP, ENROLL, TEST_SET_CONFIG).
"""
import re
import pathlib

p = pathlib.Path("/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/src/ta_host.c")
s = p.read_text()
orig = s

if "cmd_len(" not in s:
    anchor = "static long ta_invoke(void *req, void *cmd, uint32_t len){"
    helper = """/* v91: the CA rejects short command buffers (GF_ERROR_BAD_PARAMS 1003).
 * invoke_cmd() honours TA_PADLEN; this is the same rule for the direct
 * ta_invoke() call sites (SAVE and friends). */
static uint32_t cmd_len(uint32_t len){
\tconst char *pad = getenv("TA_PADLEN");
\tuint32_t p;
\tif (!pad)
\t\treturn len;
\tp = (uint32_t)strtoul(pad, NULL, 0);
\treturn p > len ? p : len;
}

"""
    assert anchor in s
    s = s.replace(anchor, helper + anchor, 1)

# wrap CB_SHIFT + SZ_* arguments of direct ta_invoke calls
pat = re.compile(r"ta_invoke\(req, cmdbuf,\s*\n?\s*(CB_SHIFT \+ SZ_[A-Z_]+)\)")
n = len(pat.findall(s))
s = pat.sub(lambda m: "ta_invoke(req, cmdbuf, cmd_len(%s))" % m.group(1), s)
print("wrapped", n, "direct ta_invoke sites")

p.write_text(s)
print("changed:", s != orig, "size:", len(s))
