#!/usr/bin/env python3
"""v189: give the *auth* loops the same cheap DAC tier that fixed enroll.

In enroll, the 1107 storm only stopped once pg_wait_press() did
hw_set_mode(6) (reload DAC from OTP) + reprogram_dac_from_otp() before
falling back to reset pulses. The auth loops still began with a bare
sensor_reset_chip(), which never restores a drifted DAC, so a press at
the wrong moment put auth straight into a 1107 storm (23:43 run).
"""
import re
import sys

PATH = "src/ta_host_v100_presence.c"

src = open(PATH, "r", encoding="utf-8", errors="surrogateescape").read()

CHEAP = """if (n1107 <= 2) {
								/* v189: reload the DAC from OTP first -- a
								 * reset pulse alone cannot undo drift. */
								typedef long (*hwsm_t)(uint32_t);
								hwsm_t set_mode =
									(hwsm_t)(uintptr_t)(TA_BASE + 0x2c990);
								long rr = set_mode(6);
								fprintf(stderr,
									"[auth] 1107 #%d -> cheap dac reload (set_mode6=%ld)\\n",
									n1107, rr);
								usleep(300 * 1000);
								reprogram_dac_from_otp();
							} else if (n1107 <= 4) {
								sensor_reset_chip();
							} else"""

# --- arm loop -------------------------------------------------------------
arm_old = """if (n1107 >= 3)
								heavy = 1;
							else
								sensor_reset_chip();"""
arm_new = CHEAP + """
								heavy = 1;"""
src, n1 = re.subn(re.escape(arm_old), arm_new, src)

# --- poll loop ------------------------------------------------------------
poll_old = """if (n1107 >= 3) {
						/* v73b: same heavy recovery the enroll loop"""
poll_new = """if (n1107 <= 2) {
						/* v189: cheap tier first (see the arm loop). */
						typedef long (*hwsm_t)(uint32_t);
						hwsm_t set_mode =
							(hwsm_t)(uintptr_t)(TA_BASE + 0x2c990);
						long rr = set_mode(6);
						fprintf(stderr,
							"[auth] 1107 #%d -> cheap dac reload (set_mode6=%ld)\\n",
							n1107, rr);
						usleep(300 * 1000);
						reprogram_dac_from_otp();
					} else if (n1107 <= 4) {
						sensor_reset_chip();
					} else if (n1107 >= 3) {
						/* v73b: same heavy recovery the enroll loop"""
src, n2 = re.subn(re.escape(poll_old), poll_new, src)

print("arm patches:", n1, "poll patches:", n2)
if n1 != 1 or n2 != 1:
    sys.exit("unexpected match count -- aborting")

open(PATH, "w", encoding="utf-8", errors="surrogateescape").write(src)
print("written")
