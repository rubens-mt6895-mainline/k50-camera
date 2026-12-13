#!/bin/bash
# goodix-fp-syncslots -- make the Goodix TA's persistent template store loadable.
#
# Root cause found 2026-10-06 22:45 (K50 rubens / mt6895, ta_host v86b port):
# the trustlet's gf_ta_load_finger walks EVERY per-user template slot
# (max_fingers_per_user = 5, as printed by gf_algo_common_init) and returns
# GF_ERROR_READ_SECURE_OBJECT_FAILED (errno 1034) as soon as one
# /var/lib/goodixta/finger_0_<i>.so is missing.  That 1034 aborts the whole
# load, so the TA is left with an EMPTY fingerlist and every auth press ends in
# GF_ERROR_NOT_MATCH (1006) -- the 2026-10-06 22:36 run had 6/6 presses
# "no match" for exactly this reason (the template itself was read fine).
#
# Enrollment only ever writes slot 0 (finger_<group>_0.so), so slots 1..4 have
# to be replicated from it.  The TA then writes its own *_bak.so backup objects
# while loading ("sync data to backup object"), so those need not be created.
#
# Second mismatch, same session: the auth path asks for the ASP feature object
# asp_template_features_<group>_1.so (fid 1) while the enroll-time save wrote
# asp_template_features_<group>_-1.so (poisoned fid), which made
# gf_algo_asp_load_templates_features fail and break the load as well.
#
# 2026-10-17 17:3x (v106): the TA no longer uses group 0.  v106 enrolled as
# group_id 855638016, i.e. it writes finger_855638016_0.so -- the old
# hard-coded finger_0_0.so check therefore failed with exit 1 and the caller
# piped that error into `tail -5`, which HID it.  The ASP fid-1 copy was
# silently skipped, so every subsequent auth loaded the poisoned fid=-1 object.
# FIX: discover the group id from the store instead of hard-coding 0.
#
# 2026-10-07: the fid-1 ASP copy is now FORCED (not only when missing), because a
# re-enrollment rewrites asp_template_*_0_-1.so and would otherwise leave the
# previous enrollment's stale _0_1.so in place.
#
# Usage: goodix-fp-syncslots     (idempotent; run after every enrollment)
set -e
D=/var/lib/goodixta

# Discover the group: newest finger_<group>_0.so that is not a _bak object.
BASE=$(ls -t "$D"/finger_*_0.so 2>/dev/null | grep -v '_bak\.so$' | head -1)
if [ -z "$BASE" ]; then
	echo "goodix-fp-syncslots: no finger_<group>_0.so in $D" >&2
	ls -l "$D" >&2 || true
	exit 1
fi
GRP=$(basename "$BASE" .so | sed 's/^finger_\(.*\)_0$/\1/')
echo "goodix-fp-syncslots: group=$GRP base=$(basename "$BASE")"

for i in 1 2 3 4; do
	cp -f "$BASE" "$D/finger_${GRP}_${i}.so"
done
# ASP feature objects live per (group, fid); the enroll-time save wrote fid=-1.
if [ -f "$D/asp_template_features_${GRP}_-1.so" ]; then
	cp -f "$D/asp_template_features_${GRP}_-1.so" "$D/asp_template_features_${GRP}_1.so"
	[ -f "$D/asp_template_score_${GRP}_-1.so" ] && cp -f "$D/asp_template_score_${GRP}_-1.so" "$D/asp_template_score_${GRP}_1.so"
fi
chown k50:k50 "$D"/finger_${GRP}_*.so "$D"/asp_template_*.so 2>/dev/null || true
ls -l "$D"/finger_${GRP}_*.so "$D"/asp_template_*.so
echo "slot sizes: $(stat -c %s "$BASE") (Oct-1 proven template was 57719)"
