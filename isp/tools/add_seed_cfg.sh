#!/bin/bash
# add_seed_cfg.sh -- 给 ta_host.c 加 TA_SEED_CFG（空 store 引导时补 algo cfg 的 stock 值）
set -eu
F=/mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta/src/ta_host.c
grep -q 'TA_SEED_CFG' "$F" && { echo "already patched"; exit 0; }
cp "$F" "$F.pre_seedcfg"
python3 - "$F" <<'PYEOF'
import sys
p = sys.argv[1]
s = open(p).read()
anchor = """	if (!(maxf == 32 && min_t == 26)) {
		if (state != -1)"""
seed = """	/* v88 (empty-store bootstrap): on a wiped /var/lib/goodixta the TA's own
	 * config blob is all zeroes, so gf_algo_common_init() memcpy()s
	 * max_fingers_per_user=0 into the algo cfg and
	 * gf_fingerlist_is_enroll_allowed() answers
	 * GF_ERROR_REACH_FINGERS_UPLIMIT ("used_count:0, max_count:0"): the very
	 * first enrollment can never start.  TA_SEED_CFG=1 writes the documented
	 * stock values into the struct after the init memcpy so the gate opens.
	 * Offsets/values from the gf_algo_common_init comment above. */
	if (getenv("TA_SEED_CFG") && maxf == 0 && min_t == 0 && cur == 0) {
		static const struct { uint32_t off, val; } seed[] = {
			{ 256, 32 },	/* max_fingers */
			{ 260, 5 },	/* max_fingers_per_user */
			{ 264, 0 },	/* support_bio_assay */
			{ 268, 26 },	/* enrolling_min_templates */
			{ 272, 25 },	/* valid_image_quality_threshold */
			{ 276, 65 },	/* valid_image_area_threshold */
			{ 280, 100 },	/* duplicate_finger_overlay_score */
			{ 284, 15 },	/* increase_rate_between_stitch_info */
			{ 296, 0 },	/* authenticate_order */
			{ 300, 20 },	/* template_update_save_threshold */
		};
		unsigned i;
		for (i = 0; i < sizeof(seed) / sizeof(seed[0]); i++)
			*(volatile uint32_t *)(uintptr_t)(ALGO_CFG_VADDR + seed[i].off) =
				seed[i].val;
		fprintf(stderr, "[loader] TA_SEED_CFG: algo cfg was all zero, wrote "
			"stock values (max_fingers=32 per_user=5 min_tpl=26)\\n");
		return;
	}
	if (!(maxf == 32 && min_t == 26)) {
		if (state != -1)"""
assert s.count(anchor) == 1, "anchor not unique"
s = s.replace(anchor, seed)
open(p, 'w').write(s)
print("patched")
PYEOF
cd /mnt/d/K50-Debian/refs/luis_goodix_ta/goodix-ta
make 2>&1 | grep -E 'error|warning: .*TA_SEED|^cc|aarch64' | head -5
ls -l bin/ta_host && md5sum bin/ta_host
cp bin/ta_host /tmp/ta_host.v88
echo "built as /tmp/ta_host.v88"
