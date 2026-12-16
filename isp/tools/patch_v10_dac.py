#!/usr/bin/env python3
"""v10: dump the sensor analog-trim / DAC register bank and replay the stock
chicago_hu_update_dac_register_from_opt sequence through the TA's own register
accessor (0x41c400).

Env:
  DAC_TRIM=1     after CMD_INIT: probe the bank, replay the stock write
                 sequence, probe again
  DAC_TRIM_ONLY  probe without writing
"""
import sys

P = "/mnt/d/K50-Debian/refs/luis_goodix_ta_v2/goodix-ta/src/ta_host.c"
src = open(P, encoding="utf-8").read()

if "stock_dac_seq" in src:
    sys.exit("already patched")

HELPERS = r'''
/* ---- v10: sensor analog trim / DAC bank -------------------------------- */
static const uint16_t g_reg_bank[] = {
	0x0000, 0x0130, 0x0140, 0x0200, 0x0202, 0x0206,
	0x0220, 0x0236, 0x0238, 0x023a, 0x0126, 0x00c8,
};

static void reg_probe(const char *tag)
{
	unsigned i;

	fprintf(stderr, "[regs %s]", tag);
	for (i = 0; i < sizeof(g_reg_bank) / sizeof(g_reg_bank[0]); i++) {
		uint16_t v = 0xdead;
		long r = sensor_reg(g_reg_bank[i], 0, &v);

		fprintf(stderr, " %03x=%04x%s", g_reg_bank[i], v,
			r ? "!" : "");
	}
	fprintf(stderr, "\n");
}

static long reg_write(uint16_t reg, uint16_t val, const char *why)
{
	uint16_t v = val, back = 0xdead;
	long w = sensor_reg(reg, 1, &v);
	long r = sensor_reg(reg, 0, &back);

	fprintf(stderr, "[regwr] %s %03x <= %04x (wr=%ld) readback=%04x%s\n",
		why, reg, val, w, back, r ? " (read fail)" : "");
	return w;
}

/* Stock order, straight out of the retail talog
 * (chicago_hu_update_dac_register_from_opt, 2026-11-06 capture):
 *   READ 0x0130 -> 0xC064, WRITE 0xD064, 0x0140=0001, READ 0x0220 -> 0x0BD8,
 *   WRITE 0x0220=0x0BD8, 0x0200=0x1F24, 0x0202=0001, 0x0206=008A,
 * then milan_update_dac_value writes 0x220=0x0BD8 0x236=00BE 0x238=00BD
 * 0x23A=00BC.  Note 0x220 carries the DAC in bits [15:4] plus a 4-bit
 * sub-code -- it is 0x0BD8, never 0x00BD. */
static void stock_dac_seq(void)
{
	uint16_t v = 0;

	sensor_reg(0x0130, 0, &v);
	fprintf(stderr, "[dacseq] 0x0130 read -> %04x (stock 0xC064)\n", v);
	reg_write(0x0130, 0xD064, "trim bg");
	reg_write(0x0140, 0x0001, "trim vd18");

	sensor_reg(0x0220, 0, &v);
	fprintf(stderr, "[dacseq] 0x0220 read -> %04x (stock 0x0BD8)\n", v);
	reg_write(0x0220, 0x0BD8, "dac main");
	reg_write(0x0200, 0x1F24, "trim a25");
	reg_write(0x0202, 0x0001, "trim 202");
	reg_write(0x0206, 0x008A, "trim 206");

	reg_write(0x0220, 0x0BD8, "dac[0]");
	reg_write(0x0236, 0x00BE, "dac[1]");
	reg_write(0x0238, 0x00BD, "dac[2]");
	reg_write(0x023A, 0x00BC, "dac[3]");
}
'''

A = "/* The trustlet's own command-id -> GF_CMD_* name lookup. */"
assert src.count(A) == 1
src = src.replace(A, HELPERS + "\n" + A)

B = '''	st = invoke_cmd(req, cmdbuf, cbsize, CMD_INIT, SZ_INIT, ROUTE_MAIN);
	fprintf(stderr, "[reinit] INIT   status=%u\\n", st);
	dbg_ta_state("after-init", NULL);
'''
assert src.count(B) == 1, src.count(B)
src = src.replace(B, B + '''	if (getenv("DAC_TRIM") || getenv("DAC_TRIM_ONLY")) {
		reg_probe("after-init-cmd");
		if (!getenv("DAC_TRIM_ONLY"))
			stock_dac_seq();
		reg_probe("after-dac-seq");
	}
''')

open(P, "w", encoding="utf-8").write(src)
print("patched v10")
