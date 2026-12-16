#!/usr/bin/env python3
"""v92: make the three empty-store workarounds default-on.

TA_SEED_CFG / TA_NOOP_LOADFINGER / TA_PADLEN were opt-in while the bootstrap
was being worked out.  With them the no-finger chain reaches SAVE, so the
fprintd daemon (which passes no extra env) needs them by default.
Opt-outs: TA_NO_SEED_CFG=1 / TA_LOADFINGER=1 / TA_NOPAD=1.
"""
import pathlib

p = pathlib.Path("/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/src/ta_host.c")
s = p.read_text()
orig = s

if "TA_NO_SEED_CFG" not in s:
    anchor = "int main(int argc, char **argv)\n{"
    inject = """int main(int argc, char **argv)
{
\t/* v92: empty-store bootstrap defaults.  A freshly flashed device has no
\t * finger_*.so and no auth_token, so the vendor CA refuses INIT_FINISHED /
\t * PRE_ENROLL (1003/1005) unless we seed the algo cfg, skip the finger
\t * loads and pad short command messages.  Opt out with TA_NO_SEED_CFG=1,
\t * TA_LOADFINGER=1, TA_NOPAD=1. */
\tif (!getenv("TA_NO_SEED_CFG"))
\t\tsetenv("TA_SEED_CFG", "1", 1);
\tif (!getenv("TA_LOADFINGER"))
\t\tsetenv("TA_NOOP_LOADFINGER", "1", 1);
\tif (!getenv("TA_NOPAD") && !getenv("TA_PADLEN"))
\t\tsetenv("TA_PADLEN", "536", 1);
"""
    assert anchor in s, "main() anchor missing"
    s = s.replace(anchor, inject, 1)

p.write_text(s)
print("changed:", s != orig, "size:", len(s))
