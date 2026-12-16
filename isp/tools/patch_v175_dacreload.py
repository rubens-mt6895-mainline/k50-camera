#!/usr/bin/env python3
"""v175: cheap DAC reload on 1107 inside the press gate.

The reset pulse that v168..v174 issue on 1107 cannot restore the sensor DAC:
the value lives in the chip until it is reloaded from OTP.  Every press drifts
the DAC, so the old handler turned a 12-template enrollment into an 8500-line
1107 storm.  This patch escalates instead:

    1107 #1-#2 : hw_set_mode(6) (OTP reload) + DAC from OTP   [v169, cheap]
    1107 #3-#4 : reset pulse + clear handler state            [old behaviour]
    1107 #5+   : back off 300 ms and keep going

The counter resets every time a frame is actually captured.
"""
import sys

P = "/mnt/d/K50-Debian/src/ta_host_v100_presence.c"
src = open(P, encoding="utf-8").read()

OLD = """		if (st == 1107) {
			/* DAC drift: the proven recovery is a host reset pulse
			 * plus clearing the handler's state field. */
			sensor_reset_chip();
			*(uint32_t *)(irqbuf + 0x4ffac) = 0;
			usleep(50 * 1000);
			continue;
		}
"""

NEW = """		if (st == 1107) {
			/* v175: DAC drift.  A reset pulse alone cannot restore
			 * the DAC (the value is held in the sensor until it is
			 * reloaded from OTP), so escalate:
			 *   #1-#2 : hw_set_mode(6) OTP reload + DAC from OTP
			 *   #3-#4 : reset pulse + clear handler state
			 *   #5+   : back off so a bad chip cannot spin the CPU
			 */
			typedef long (*hwsm_t)(uint32_t);
			hwsm_t set_mode =
				(hwsm_t)(uintptr_t)(TA_BASE + 0x2c990);
			n1107++;
			if (n1107 <= 2) {
				long rr = set_mode(6);
				fprintf(stderr,
					"[pg] 1107 #%u -> cheap dac reload (set_mode6=%ld)\\n",
					n1107, rr);
				usleep(300 * 1000);
				reprogram_dac_from_otp();
			} else if (n1107 <= 4) {
				fprintf(stderr, "[pg] 1107 #%u -> reset pulse\\n",
					n1107);
				sensor_reset_chip();
				*(uint32_t *)(irqbuf + 0x4ffac) = 0;
				usleep(100 * 1000);
			} else {
				fprintf(stderr, "[pg] 1107 #%u -> backoff\\n",
					n1107);
				usleep(300 * 1000);
			}
			continue;
		}
"""

if NEW.split("\n")[1] in src:
    print("already patched")
    sys.exit(0)

assert src.count(OLD) == 1, f"anchor count = {src.count(OLD)}"
src = src.replace(OLD, NEW)

# declare + reset the counter
OLD_DECL = """	long t_start = pw_now_ms();
	unsigned frames = 0;
"""
NEW_DECL = """	long t_start = pw_now_ms();
	unsigned frames = 0;
	unsigned n1107 = 0;
"""
assert src.count(OLD_DECL) == 1, "decl anchor"
src = src.replace(OLD_DECL, NEW_DECL)

OLD_FRAME = """		if (g_frame_seq != seq0 && g_frame && g_frame_len) {
			n = g_frame_len;
			for (i = 0; i < n; i++)
				sum += g_frame[i];
			*mean_out = (double)sum / n;
			frames++;
"""
NEW_FRAME = """		if (g_frame_seq != seq0 && g_frame && g_frame_len) {
			n = g_frame_len;
			for (i = 0; i < n; i++)
				sum += g_frame[i];
			*mean_out = (double)sum / n;
			frames++;
			n1107 = 0;
"""
assert src.count(OLD_FRAME) == 1, "frame anchor"
src = src.replace(OLD_FRAME, NEW_FRAME)

open(P, "w", encoding="utf-8").write(src)
print("patched v175")
