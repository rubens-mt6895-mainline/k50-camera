#!/usr/bin/env python3
"""Insert the v166 `pressgate` subcommand into src/ta_host_v100_presence.c.

Idempotent: refuses to run twice (checks for the marker).
"""
import io
import sys

SRC = "/mnt/d/K50-Debian/src/ta_host_v100_presence.c"
MARK = '!strcmp(argv[2], "pressgate")'

BLOCK = r'''
	if (!strcmp(argv[2], "pressgate")) {
		/*
		 * v166 -- "wait for a press, then take the picture".
		 *
		 * Same free-running 1016 wake->capture loop as presswatch, but
		 * instead of logging every frame it runs a hysteresis state
		 * machine on the frame mean and only KEEPS the frame that is on
		 * screen when a finger lands:
		 *
		 *   mean < PG_ENTER   idle   -> pressed   (this frame is saved)
		 *   mean > PG_EXIT    pressed-> idle
		 *
		 * Calibrated 2026-10-30 (docs/FINGERPRINT_REGFIX_20261028.md
		 * section 11.8): idle floor 137.5, press 117.0..135, so
		 * PG_ENTER=136 / PG_EXIT=138.5 separated 79 press frames from
		 * 824 idle frames with zero false positives and <=133 ms
		 * detection latency.
		 *
		 * usage: ta_host <ta> pressgate [seconds]   (default 60)
		 *   PG_ENTER=136.0    idle->press threshold on the frame mean
		 *   PG_EXIT=138.5     press->idle threshold (hysteresis)
		 *   PG_MAXPRESS=3     stop after this many presses
		 *   PG_DUMP=/path     save each gated frame as g_<n>_<t>ms.raw
		 *   PG_PERIOD_MS=50   spacing between 1016 invokes
		 */
		uint8_t req[256];
		uint8_t cmdbuf[16384];
		uint8_t *irqbuf;
		const char *dumpdir = getenv("PG_DUMP");
		double enter = getenv("PG_ENTER") ? atof(getenv("PG_ENTER")) : 136.0;
		double leave = getenv("PG_EXIT") ? atof(getenv("PG_EXIT")) : 138.5;
		int maxpress = getenv("PG_MAXPRESS") ? atoi(getenv("PG_MAXPRESS")) : 3;
		int secs = argc > 3 ? atoi(argv[3]) : 60;
		int period = getenv("PG_PERIOD_MS") ? atoi(getenv("PG_PERIOD_MS")) : 50;
		int pressed = 0, presses = 0, saved = 0;
		long t_start, press_t = 0;
		unsigned it, frames = 0;
		uint32_t seq0;

		if (g_spifd < 0) {
			fprintf(stderr, "[pg] no usable sensor SPI\n");
			return 1;
		}
		if (secs < 1 || secs > 900) secs = 60;
		if (period < 20) period = 20;
		if (maxpress < 1) maxpress = 1;
		irqbuf = calloc(1, 0x50000);
		if (!irqbuf)
			die("[pg] calloc irqbuf");
		if (dumpdir && mkdir(dumpdir, 0755) && errno != EEXIST) {
			fprintf(stderr, "[pg] cannot create %s: %s\n",
				dumpdir, strerror(errno));
			dumpdir = NULL;
		}

		ta_init();
		/* main() already power-cycled the sensor for this subcommand. */
		bringup_chain(req, cmdbuf, sizeof(cmdbuf));
		reprogram_dac_from_otp();
		dump_dac_state("pressgate");
		{
			typedef long (*dp_init_t)(void);
			dp_init_t dp_init = (dp_init_t)(uintptr_t)(TA_BASE + 0x4ee70);

			fprintf(stderr, "[pg] gf_data_process_init -> %ld\n",
				dp_init());
		}

		g_frame_capture = 1;
		t_start = pw_now_ms();
		fprintf(stderr,
			"[pg] wait for press: enter<%.1f leave>%.1f max=%d timeout=%ds period=%dms\n",
			enter, leave, maxpress, secs, period);
		for (it = 0; it < 1000000; it++) {
			uint32_t st, irqt, op;
			long t0 = pw_now_ms(), el;

			if (presses >= maxpress)
				break;
			el = t0 - t_start;
			if (el >= (long)secs * 1000)
				break;

			seq0 = g_frame_seq;
			/* The TA rewrites both gates while processing a frame, so
			 * re-seed before every invoke (the enroll v16 lesson). */
			*(volatile uint32_t *)(uintptr_t)0x982790UL = 2;
			*(uint32_t *)(irqbuf + 0x70) = 2;
			*(uint32_t *)irqbuf = 1016;
			ta_invoke(req, irqbuf, 0x50000);
			st = *(uint32_t *)req;
			irqt = *(uint32_t *)(irqbuf + 0x70);
			op = *(uint32_t *)(irqbuf + 0x74);

			if (st == 1107) {
				sensor_reset_chip();
				*(uint32_t *)(irqbuf + 0x4ffac) = 0;
				fprintf(stderr,
					"[pg] it=%u t=%ldms NEED_RESET -> reset pulse, state=0\n",
					it, pw_now_ms() - t_start);
				usleep(50 * 1000);
				continue;
			}

			if (g_frame_seq == seq0) {
				/* No new frame this round: keep waiting silently,
				 * but surface it every 20th time so a dead loop is
				 * visible in the log. */
				if (!(it % 20))
					fprintf(stderr,
						"[pg] it=%u t=%ldms noframe st=%u irq=0x%x op=%u\n",
						it, pw_now_ms() - t_start, st, irqt, op);
			} else {
				uint8_t *p = g_frame;
				uint32_t n = g_frame_len, i;
				unsigned long sum = 0, sum2 = 0, zeros = 0;
				uint8_t mn = 0xff, mx = 0;
				double mean, var;

				for (i = 0; i < n; i++) {
					uint8_t v = p[i];

					sum += v;
					sum2 += (unsigned long)v * v;
					if (!v)
						zeros++;
					if (v < mn)
						mn = v;
					if (v > mx)
						mx = v;
				}
				mean = (double)sum / n;
				var = (double)sum2 / n - mean * mean;
				if (var < 0)
					var = 0;
				frames++;

				if (!pressed && mean < enter) {
					pressed = 1;
					presses++;
					press_t = pw_now_ms() - t_start;
					fprintf(stderr,
						"[pg] PRESS #%d t=%ldms mean=%.1f std=%.1f\n",
						presses, pw_now_ms() - t_start,
						mean, sqrt(var));
					if (dumpdir) {
						char path[512];
						FILE *fo;

						snprintf(path, sizeof(path),
							"%s/g_%02d_%ldms.raw",
							dumpdir, presses,
							pw_now_ms() - t_start);
						fo = fopen(path, "wb");
						if (fo) {
							fwrite(p, 1, n, fo);
							fclose(fo);
							saved++;
						}
					}
				} else if (pressed && mean > leave) {
					pressed = 0;
					fprintf(stderr,
						"[pg] RELEASE t=%ldms mean=%.1f held=%ldms\n",
						pw_now_ms() - t_start, mean,
						pw_now_ms() - t_start - press_t);
				} else if (pressed) {
					fprintf(stderr,
						"[pg] hold t=%ldms mean=%.1f\n",
						pw_now_ms() - t_start, mean);
				}
			}

			el = pw_now_ms() - t0;
			if (el < period)
				usleep((unsigned)(period - el) * 1000u);
		}
		g_frame_capture = 0;
		fprintf(stderr,
			"[pg] done: presses=%d saved=%d frames=%u in %ldms\n",
			presses, saved, frames, pw_now_ms() - t_start);
		free(irqbuf);
		return 0;
	}
'''


def main():
    with open(SRC, "r", encoding="utf-8") as f:
        src = f.read()
    if MARK in src:
        print("already patched")
        return 0

    anchor = '\tif (!strcmp(argv[2], "presswatch")) {'
    if anchor not in src:
        print("anchor not found")
        return 1
    src = src.replace(anchor, BLOCK.lstrip("\n") + anchor, 1)

    # whitelists: add pressgate next to each presswatch entry
    n = 0
    out = []
    i = 0
    needle = '!strcmp(argv[2], "presswatch")'
    while True:
        j = src.find(needle, i)
        if j < 0:
            out.append(src[i:])
            break
        out.append(src[i:j + len(needle)])
        k = j + len(needle)
        rest = src[k:k + 6]
        if rest.startswith(" ||"):
            out.append(' ||\n\t\t    ' + MARK)
            n += 1
        elif rest.startswith(")"):
            out.append(' ||\n\t\t    ' + MARK)
            n += 1
        i = k
    src = "".join(out)
    with open(SRC, "w", encoding="utf-8") as f:
        f.write(src)
    print("inserted block + %d whitelist entries" % n)
    return 0


if __name__ == "__main__":
    sys.exit(main())
