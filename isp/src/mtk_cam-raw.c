// SPDX-License-Identifier: GPL-2.0
//
// Copyright (c) 2019 MediaTek Inc.

#include <linux/clk.h>
#include <linux/component.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/iommu.h>
#include <linux/interrupt.h>
#include <linux/iopoll.h>
#include <linux/module.h>
#include <linux/of_platform.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/pm_runtime.h>
#include <linux/vmalloc.h>
#include <linux/suspend.h>
#include <linux/rtc.h>
#include <linux/mfd/syscon.h>
#include <linux/regmap.h>
#include <linux/workqueue.h>

#include <media/v4l2-device.h>
#include <media/v4l2-event.h>
#include <media/v4l2-ioctl.h>
#include <media/v4l2-subdev.h>

#include <soc/mediatek/smi.h>

#include "mtk_cam.h"
#include "mtk_cam-feature.h"
#include "mtk_cam-raw.h"
#include "mtk_cam-regs.h"
#include "mtk_cam-video.h"
#include "mtk_cam-seninf-if.h"
#include "mtk_cam-tg-flash.h"
#include "mtk_camera-v4l2-controls.h"
#include "mtk_camera-videodev2.h"

#include "mtk_cam-dmadbg.h"
#include "mtk_cam-raw_debug.h"

#include "mtk_cam-hsf.h"

#include "mtk_cam-trace.h"
/* Vendor CAM_YUV (page 5) MAIN-table replay data, extracted from the Android
 * CQ dump; see isp/cam-yuv-plan.md. Only used when p_yuv is set. */
#include "mtk_cam-yuv-tbl.h"
/* Raw page-3 vendor MAIN blocks our curated rubens_kcq_tbl omitted. */
#include "mtk_cam-raw-extra-tbl.h"
/* Vendor raw 'servant' coefficient images (page-3 0x6000..0x77f4). */
#include "mtk_cam-raw-servant-tbl.h"
#include "mtk_cam-raw-vendor-cq-tbl.h"
/* Full vendor raw page-3 table (photo/image scenario values). */
#include "mtk_cam-raw-full-tbl.h"
#include "mtk_cam-page5-table.h"
#ifdef CAMSYS_TF_DUMP_71_1
#include <dt-bindings/memory/mt6983-larb-port.h>
#endif

static unsigned int debug_raw;
module_param(debug_raw, uint, 0644);
MODULE_PARM_DESC(debug_raw, "activates debug info");

static int debug_raw_num = -1;
module_param(debug_raw_num, int, 0644);

/* K50 bring-up (rubens/MT6895): only one raw device (cam_raw_a) exists.
 * Keep the resource calculation single-raw, otherwise the driver selects
 * twin (hwn) mode and dereferences a non-existent slave raw device in
 * get_slave_raw_dev()/mtk_cam_dev_config().
 */
static bool k50_single_raw = true;
module_param(k50_single_raw, bool, 0644);
MODULE_PARM_DESC(debug_raw_num, "debug: num of used raw devices");

static int debug_pixel_mode = -1;
module_param(debug_pixel_mode, int, 0644);
MODULE_PARM_DESC(debug_pixel_mode, "debug: pixel mode");

static int debug_clk_idx = -1;
/* K50: 1 = 不写 CAMCTL head 块（0x0000/0x0060/0x00a4/0x00cc），
 * 厂商 CQ 里没有这几个寄存器；0x00a4 是 FBC_RCNT_INC（写即自增）。
 */
int rubens_p_no_head;

/* K50: 0 = MAIN 表不再写 CAMCTL 头部(0x000/0x060/0x0a4/0x0cc/0x100)，
 * 与厂商一致（厂商只把头部放在 SUB 表里）。1 = 历史行为。
 */
int rubens_p_main_head = 1;
static int p_main_isolate;
module_param(p_main_isolate, int, 0644);
MODULE_PARM_DESC(p_main_isolate,
    "K50: isolate MAIN/SUB - skip SUB-type regs in MAIN table (vendor parity)");

/* K50: EXTERNAL-TABLE DMA buffer for coefficient tables (vendor parity).
 * Vendor CQ uses 4 EXTERNAL-TABLE descriptors pointing to external DMA memory
 * instead of inlining 1836 words into the CQ buffer. */
static u32 *rubens_ext_tbl_va;
static dma_addr_t rubens_ext_tbl_dma;
static size_t rubens_ext_tbl_size;
static int p_ext_table;
module_param(p_ext_table, int, 0644);
MODULE_PARM_DESC(p_ext_table,
    "K50: use EXTERNAL-TABLE descriptors for coefficient tables (vendor parity)");

/* K50: EXTERNAL-TABLE init — allocate DMA buffer and copy coefficient tables.
 * Vendor CQ uses EXTERNAL-TABLE descriptors: values_iova points to external
 * DMA memory instead of inline values in the CQ buffer.  4 tables:
 *   0x6000 (511 words) + 0x67fc (511) + 0x6ff8 (511) + 0x77f4 (303) = 1836 words
 */
static int rubens_ext_tbl_init(struct mtk_raw_device *dev)
{
	size_t total = (511 + 511 + 511 + 303) * sizeof(u32);

	if (rubens_ext_tbl_va)
		return 0;	/* already allocated */

	rubens_ext_tbl_va = dma_alloc_coherent(dev->dev, total,
					       &rubens_ext_tbl_dma,
					       GFP_KERNEL);
	if (!rubens_ext_tbl_va) {
		dev_info(dev->dev, "K50-EXTTBL alloc failed\n");
		return -ENOMEM;
	}
	rubens_ext_tbl_size = total;
	/* Copy the 4 coefficient tables into the DMA buffer */
	memcpy(rubens_ext_tbl_va, rubens_vcq_11, 511 * sizeof(u32));
	memcpy(rubens_ext_tbl_va + 511, rubens_vcq_12, 511 * sizeof(u32));
	memcpy(rubens_ext_tbl_va + 1022, rubens_vcq_13, 511 * sizeof(u32));
	memcpy(rubens_ext_tbl_va + 1533, rubens_vcq_14, 303 * sizeof(u32));
	dev_info(dev->dev,
		 "K50-EXTTBL allocated %zu bytes dma=%pad\n",
		 total, &rubens_ext_tbl_dma);
	return 0;
}

/* K50: emit an EXTERNAL-TABLE descriptor — values_iova points to external
 * DMA memory (vendor parity).  Returns 1 on success, 0 on failure.
 */
static inline int mtk_cq_append_ext(struct mtk_cq_builder *b, u32 reg_base,
				    dma_addr_t ext_iova, int n)
{
	struct mtk_cq_desc *d = b->desc;

	mtk_cq_desc_addr(d, reg_base);
	d->ctrl |= (n - 1) << MTK_CQ_DESC_COUNT_S;
	d->values_iova = ext_iova;
	b->desc++;
	return 1;
}
module_param_named(p_main_head, rubens_p_main_head, int, 0644);
MODULE_PARM_DESC(p_main_head,
	"K50: 1 = also write CAMCTL head in the MAIN table (default); 0 = SUB only, like the vendor");
/* 已成功 compose 的次数（p_no_head>=4 时用来保留首次的 FBC 增计数） */
int rubens_compose_done_cnt;
module_param_named(p_no_head, rubens_p_no_head, int, 0644);
MODULE_PARM_DESC(p_no_head,
	"K50: skip CAMCTL head writes (0x0/0x60/0xa4/0xcc) not present in vendor CQ");

/* K50: 1 = 只用内核直写 CQ（不发 CCU APPLY_CQ IPC），避免每帧双份 apply */
static int p_kernel_cq_only;
module_param(p_kernel_cq_only, int, 0644);
MODULE_PARM_DESC(p_kernel_cq_only,
	"K50: skip ccu_apply_cq() IPC; the CQ is programmed by the kernel directly");

static int raw_cq_debug;
/* CAMCTL head-chunk values (vendor servant_config_camctl), sweepable */
static uint p_ctl_en = 0x15;    /* CTL_EN (vendor) */
static uint p_en2 = 0x7;        /* EN2 (vendor) */
static uint p_mod5 = 0x7ff;     /* 0x010 MOD5_EN (vendor ground truth) */
static uint p_mod6 = 0x08;      /* 0x014 MOD6_EN (vendor) */
static int ut_mode = 1;         /* 1 = UT-exact apply (THR0+SUB2+trigger only) */
module_param(debug_clk_idx, int, 0644);
MODULE_PARM_DESC(debug_clk_idx, "debug: clk idx");
module_param(raw_cq_debug, int, 0644);
MODULE_PARM_DESC(raw_cq_debug, "debug: 1 = minimal CQ probe table (magic writes to TG_XENON_FLASH_CTL)");
module_param(p_ctl_en, uint, 0644);
MODULE_PARM_DESC(p_ctl_en, "CQ CAMCTL head: CTL_EN value");
/* libccd A/B: when non-zero this FORCES the head's CTL_EN verbatim, ignoring
 * p_imgo / p_imgo_ctl_en / p_pmrg_mode. Vendor libccd servant_config_camctl()
 * ends with A0 &= 0xfffdfffe (clears bit0 AND bit16), i.e. the snapshot value
 * 0x16015 is submitted as 0x06014 — a difference no round so far has tested.
 */
static uint p_ctl_en_raw;
module_param(p_ctl_en_raw, uint, 0644);
MODULE_PARM_DESC(p_ctl_en_raw, "CQ CAMCTL head: forced CTL_EN (0 = derive)");
module_param(p_en2, uint, 0644);
MODULE_PARM_DESC(p_en2, "CQ CAMCTL head: EN2 value");
module_param(p_mod5, uint, 0644);
MODULE_PARM_DESC(p_mod5, "CQ CAMCTL head: MOD5_EN (outputs)");
module_param(p_mod6, uint, 0644);
MODULE_PARM_DESC(p_mod6, "CQ CAMCTL head: MOD6_EN (inputs)");
/* libccd composes an 11-word CAMCTL head (0x000..0x028) but only the first
 * six words are known from captures; 0x018..0x028 come from its per-session
 * state.  Comma-separated hex replays them ("" = keep the 6-word head). */
static char *p_head_ext;
module_param(p_head_ext, charp, 0644);
MODULE_PARM_DESC(p_head_ext,
		 "extra CAMCTL head words 0x018..0x028 as hex, comma separated");
/* What the composer last put into the CAMCTL head descriptor (0x000..0x028),
 * kept for the p_page_dump diff.  n = number of words actually appended. */
static u32 rubens_head_intent[11];
static int rubens_head_intent_n;
/* TG block values the driver force-wrote on the last apply (RUBENS-TGFORCE2),
 * 0xdeadbeef = no write yet this boot. */
static u32 rubens_tg_sen_wr = 0xdeadbeef;
static u32 rubens_tg_vf_wr = 0xdeadbeef;
module_param(ut_mode, int, 0644);
MODULE_PARM_DESC(ut_mode, "1 = vendor-UT-exact apply_cq (THR0+SUB2+trigger only)");

static int p_nodb;		/* 1 = clear CQ_DB_EN (direct fetch path) */
module_param(p_nodb, int, 0644);
MODULE_PARM_DESC(p_nodb, "1 = clear CQ_DB_EN at init (direct CQ fetch)");

static int p_no_scq;		/* 1 = legacy CQ: never set SCQ_EN */
module_param(p_no_scq, int, 0644);
MODULE_PARM_DESC(p_no_scq, "1 = legacy CQ mode, don't enable SCQ");

/* Probe: replace the THR0 base with an UNMAPPED iova (module param, hex).
 * If the faulting iova follows this value, the desc fetch samples the
 * THR0 registers; if it stays 0x0 the real fetch source lives elsewhere.
 */
static ulong p_thr0_override;
module_param(p_thr0_override, ulong, 0644);
MODULE_PARM_DESC(p_thr0_override, "hex iova: override THR0 base (unmapped probe)");

/* Last-composed CQ buffer (kernel va + iova), for the fault hook DRAM dump */
static void *rubens_cq_va;
static dma_addr_t rubens_cq_iova;
static unsigned int rubens_cq_size;
static const u32 rubens_aa_tbl[119] = {
	0x00000001, 0x00080008, 0x00240012, 0x00240012, 0x00600080, 0x02000200,
	0x00000200, 0x00000fff, 0x0000ffff, 0x0000ffff, 0x0000ffff, 0x00000001,
	0x00000001, 0x00000001, 0x00000ffe, 0x00000ffe, 0x00000ffe, 0x00040004,
	0x00000004, 0x0fe00fe0, 0x00000ffe, 0x0001948b, 0x0000ca46, 0x0001948b,
	0x00000065, 0x00000001, 0x00000001, 0x00000000, 0x02000200, 0x00000200,
	0x020001f0, 0x000001f1, 0x020001f0, 0x000001f1, 0x020001f0, 0x000001f1,
	0x03ef00ff, 0x00000000, 0x00000000, 0x3f653d55, 0x3eb83e45, 0x3f653ccd,
	0x3e453d90, 0x00043f65, 0x3ec63e0a, 0x00223f65, 0x3e0a3d9a, 0x00bc0004,
	0x3ec63e0a, 0x018400bc, 0x3ec63e3e, 0x00bc0022, 0x3e0a3d9a, 0x00000000,
	0x00000000, 0x00000000, 0x00000000, 0x00000200, 0x00000000, 0x00000200,
	0x00000000, 0x00090200, 0xffffff65, 0xfffffd9a, 0xfffffccd, 0xfffffd90,
	0x00000000, 0x02000200, 0x00000200, 0x02000200, 0x00000200, 0x0fff0fff,
	0x00000fff, 0x00000200, 0x00000000, 0x00000200, 0x00000000, 0x00090200,
	0x000000fe, 0x00003f3f, 0x21034444, 0x00004444, 0x06c70000, 0x02430000,
	0x06c70000, 0x02430000, 0x06c70000, 0x02430000, 0x06c70000, 0x02430000,
	0x06c70000, 0x02430000, 0x051501b1, 0x01b20090, 0x21031111, 0x00004411,
	0x06c70000, 0x02430000, 0x06c70000, 0x02430000, 0x06c70000, 0x02430000,
	0x06c70000, 0x02430000, 0x06c70000, 0x02430000, 0x051501b1, 0x01b20090,
	0x00000000, 0x00000000, 0x00000007, 0x00000295, 0x06c70243, 0x00000000,
	0x00000000, 0x00000001, 0x01000000, 0x01000fff, 0x00000000,
};

/*
 * Vendor raw-CQ register replay, extracted from the Android
 * RUBENS-CQTRACE capture (dmesg-android-cam3.txt). Offsets are the low 16
 * bits of the absolute raw-A register address (ctrl[31:27] carries
 * addr[20:16] = 3). This is the exact front-end/3A programming the
 * vendor applied on the initial CQ. It EXCLUDES the DMA base registers
 * (set to our own buffers below), the 0x2840 AA table (rubens_aa_tbl) and
 * the 0x6000 servant coefficient blocks whose values lived in a separate
 * buffer.
 */
static const u32 rubens_kcq_vals[] = {
	/* TG (0x700): the vendor writes VF_CON=0 in the initial table and
	 * enables VF later out-of-band (mtk_cam_req_seninf_change); with
	 * ut_mode=1 that path is skipped, so enable VF data right here
	 * (TG_VFDATA_EN=BIT(0)) or the TG never starts a frame. */
	0x06010011, 0x00000001, 0x12200000, 0x0d900000, 0x00000000, 0x00000018,
	0xffffffff, 0x00000020, 0x00000000, 0x00000000, 0x00000101, 0x00000002,
	0x000f0258, 0x121f0000, 0x00000d90, 0x000f04e0, 0x121f0000, 0x00000d90,
	0x090f0000, 0x0d8f0000, 0x00000000, 0xc0000000, 0x005601d4, 0x038a0930,
	0x06e70600, 0x06c811ac, 0x93000000, 0x00a802f0, 0x02c209f4, 0x08aee600,
	0x530a2400, 0x01414640, 0x24800000, 0x05e02800, 0x80000000, 0x00800000,
	0x1e040090, 0x10010000, 0x08400000, 0x20000000, 0x02660007, 0x78000000,
	0x14b00000, 0x01ffe000, 0x01fffffe, 0x01fffffe, 0x01ffe000, 0x01fffffe,
	0x01fffffe, 0x01ffe000, 0x01fffffe, 0x01fffffe, 0x01ffe000, 0x01fffffe,
	0x01fffffe, 0x00000078, 0x40040000, 0x40040000, 0xbb800000, 0x50000000,
	0xf8000000, 0x05000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	0x00000000, 0xfffc0000, 0xfffc0000, 0xfffc0000, 0xfffc0000, 0xf0800000,
	0x00000000, 0x0d8f121f, 0x0000000f, 0x00000110, 0x00000064, 0x00010d00,
	0x038c033e, 0x00000200, 0x0121013c, 0x00000200, 0x02220222, 0x02220222,
	0x003fff00, 0x003fff00, 0x003fff00, 0x003fff00, 0x00000000, 0x00000000,
	0x0000100f, 0x0000100f, 0x0000100f, 0x0000100f, 0x00000000, 0x70400000,
	0x00020091, 0x0002006c, 0x00910070, 0x00910070, 0x00000014, 0x00000000,
	0x12200d90, 0x0200038c, 0x033e0200, 0x00ffffff, 0x00000000, 0x00000000,
	0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000, 0x00000000,
	0x04000000, 0x0c400900, 0x0f040e10, 0x10000f81, 0x08000000, 0x0e000c00,
	0x0f800f00, 0x10000fc0, 0x06814020, 0x07d1e874, 0x0000007f, 0x04034012,
	0x01100400, 0x003fffff, 0x007fffff, 0x00020f0e, 0x0000000b, 0x0000000f,
	0xffffffff, 0x00000010, 0x0000080a, 0x01b201d0, 0x0008011a, 0x00070097,
	0x00080040, 0x0000003f, 0x07000900, 0x01cf0000, 0x01b10000, 0x00000001,
	0x0d901220, 0x0000000f, 0x00000022, 0x00000000, 0x00000000, 0x00000000,
	0x00000000, 0x00000fff, 0x20081010, 0x00020000, 0x00160009, 0x0045002a,
	0x00910067, 0x00fb00c2, 0x0187013d, 0x023401d9, 0x03050298, 0x03fa037b,
	0x05150483, 0x065505b0, 0x07bc0704, 0x094b087f, 0x0b020a21, 0x0ce20bed,
	0x0eeb0de1, 0x00000fff, 0x00000010, 0x00000001, 0x121f0000, 0x0d8f0000,
	0x090f0000, 0x0d8f0000, 0x00000000, 0x00000011, 0x121f0000, 0x0d8f0000,
	0x00000fff, 0x0000005f, 0x00001000, 0x000059ff, 0x00000000, 0x00005a00,
	0x090f0000, 0x0d8f0000, 0x00000000, 0x08dcf077, 0x1c4c4c4c, 0x0000036e,
	0x00001220, 0x04900618, 0x00100010, 0x00100010, 0x0047005f, 0x242b240f,
	0x00020a16, 0x00000000, 0x22251d0a, 0xfffb0817, 0xfffffff3, 0x18150d04,
	0x16171b1b, 0x04080910, 0xac49109f, 0x2aad2ca4, 0xd765109f, 0x115d25e0,
	0x00000000, 0x00000000, 0x000000f0, 0x00000100, 0x80604020, 0xffe0c0a0,
	0x00000100, 0x80604020, 0xffe0c0a0, 0x00000100, 0x80604020, 0xffe0c0a0,
	0x00000100, 0x80604020, 0xffe0c0a0, 0x00000010, 0x00000000, 0x00000000,
	0x00000000, 0x02000100, 0x07ff0400, 0x00020010, 0x00080004, 0x00200010,
	0x00800040, 0x02000100, 0x07ff0400, 0x00000bdf, 0x00000046, 0x00000be0,
	0x090f0000, 0x0d8f0000, 0x00000000, 0x00000011, 0x0000000b, 0x003a0072,
	0x003a0073, 0x0028001e, 0x000027a6, 0x000013d3, 0x000027a6, 0x00000801,
	0x000001df, 0x0000001d, 0x000001e0, 0x00000000, 0x000001df, 0x0000001d,
	0x000001e0, 0x00000000, 0x090f0000, 0x0d8f0000, 0x00000000, 0x00000011,
	0x00000004, 0x00140000, 0x04760182, 0x00000036, 0x00000010, 0x00001414,
	0x00001d1d, 0x00002a2a, 0x00003e3e, 0x00005858, 0x00007e7e, 0x0000b4b4,
	0xffff0a46, 0x0000002f, 0x00000d61, 0x00000030, 0x00000000, 0x00000031,
	0x00000030, 0x001f01a0, 0x090f0000, 0x00000d90, 0x00000000, 0x00000000,
	0x00018950, 0x00018950, 0x00018950, 0x0000c4a8, 0x0000c4a8, 0x0000c4a8,
	0x00000000, 0x0001ffff, 0x0003ffff, 0x10001000, 0x00ff000a, 0x00000fff,
	0x0000ffff, 0x00000101, 0x090f0000, 0x06c70000,
};

static const struct { u32 off; u16 cnt; u16 idx; } rubens_kcq_tbl[] = {
	{ 0x0700,   5,    0 }, { 0x0724,   3,    5 }, { 0x075c,   1,    8 },
	{ 0x0764,   1,    9 }, { 0x0770,   1,   10 }, { 0x077c,   1,   11 },
	{ 0x0880,   3,   12 }, { 0x1000,   3,   15 }, { 0x0940,   3,   18 },
	{ 0x1040,  53,   21 }, { 0x1140,  14,   74 }, { 0x1198,   2,   88 },
	{ 0x2140,   5,   90 }, { 0x2180,   8,   95 }, { 0x21c0,  41,  103 },
	{ 0x2280,  19,  144 }, { 0x2300,   6,  163 }, { 0x231c,   4,  169 },
	{ 0x2334,   1,  173 }, { 0x236c,   5,  174 }, { 0x2394,  23,  179 },
	{ 0x2410,   2,  202 }, { 0x27c0,   3,  204 }, { 0x2800,   1,  207 },
	{ 0x2a3c,   2,  208 }, { 0x4b50,   3,  210 }, { 0x49f0,   3,  213 },
	{ 0x2680,   3,  216 }, { 0x26c0,   3,  219 }, { 0x26d0,  21,  222 },
	{ 0x272c,  24,  243 }, { 0x4c00,   3,  267 }, { 0x2e00,   3,  270 },
	{ 0x2a80,   1,  273 }, { 0x2ac4,   8,  274 }, { 0x4cb0,   4,  282 },
	{ 0x4df0,   4,  286 }, { 0x2b00,   3,  290 }, { 0x2b40,   1,  293 },
	{ 0x2b80,  13,  294 }, { 0x4d30,   4,  307 }, { 0x2480,   1,  311 },
	{ 0x2e40,   1,  312 }, { 0x24c0,   3,  313 }, { 0x25a0,   5,  316 },
	{ 0x25bc,   3,  321 }, { 0x25cc,   4,  324 }, { 0x25e8,   6,  328 },
};

/* Statistics DMA buffer: ULC writes AAHO (AE/AWB), AFO (AF), TNCSBO,
 * TSFSO_R1/R2, LTMSO and FLKO here. LSCI/AAI inputs also point into it as
 * zeroed scratch so the modules cannot fault on iova 0. */
#define RUBENS_STATS_SIZE		SZ_256K
#define RUBENS_ST_AAHO		0x0000	/* <= 0x5a00 */
#define RUBENS_ST_AFO		0x6000	/* <= 0x0be0 */
#define RUBENS_ST_TNCSBO		0x7000	/* <= 0x1000 */
#define RUBENS_ST_TSFSO1		0x8000	/* <= 0x01e0 */
#define RUBENS_ST_TSFSO2		0x8400	/* <= 0x01e0 */
#define RUBENS_ST_LTMSO		0x8800	/* <= 0x0400 */
#define RUBENS_ST_FLKO		0x9000	/* <= 0x0030 */
#define RUBENS_ST_LSCI		0xa000	/* 0x800 input scratch */
#define RUBENS_ST_UFEO		0xb000	/* UFE stats output (ULC) */

static void *rubens_stats_va;
static dma_addr_t rubens_stats_dma;
/* FHO (frame handshaker) info entry: the hardware DMA-writes the per-frame
 * handshake block here, so it must be a mapped buffer of its own. Placing it
 * at work-buffer + 0x8000 faulted (the CQ work buffer maps exactly 0x8000) and
 * aborted the CQ frame handshake, leaving REG_FRAME_SEQ_NUM stuck at 0. */
static void *rubens_fho_va;
static dma_addr_t rubens_fho_dma;
/* CQI fetch scratch (test61): all four CQI ports aim here when p_cqi_base=1 */
static void *rubens_cqi_va;
static dma_addr_t rubens_cqi_dma;
static int rubens_stats_dumps;
static struct delayed_work rubens_stats_dwork;
static int p_stats_dump = 1;
module_param(p_stats_dump, int, 0644);
static int p_regdump;
module_param(p_regdump, int, 0644);
/*
 * Round 19: whole-page readback instead of per-register guessing.  Dump the
 * CAMCTL outer page 0x000..0x7ff once, after the Nth raw irq message of the
 * stream, and print alongside it the eleven head words the composer believes
 * it programmed.  This answers "which part of our configuration did the
 * hardware actually accept" in a single run.
 *   0 = off, N>0 = dump once at the Nth irq message.
 */
static int p_page_dump;
module_param(p_page_dump, int, 0644);
MODULE_PARM_DESC(p_page_dump,
		 "N>0: dump CAMCTL outer page 0x000-0x800 once, at the Nth raw irq");
/*
 * Round 21 lesson: the page dump used to print_hex_dump() 2560 lines from
 * inside the irq thread (~23 s of serial console), which stalled message
 * dispatch for the whole streaming window.  The dump now snapshots the pages
 * quickly and prints only non-zero rows from a workqueue.  p_page_dump_post
 * adds a SECOND snapshot taken after the Nth FRAME_START message has been
 * dispatched (apply_cq already ran), which is the state we never observed:
 * what the CQ engine actually latched into the inner working page.
 */
/* 1 = alongside the page readback, checksum the four vendor coefficient
 * table regions (0x6000/0x67fc/0x6ff8/0x77f4) so we can tell whether the
 * hardware accepted our inline writes of the 511/511/511/303 words that the
 * vendor moves with four EXTERNAL-TABLE descriptors instead.  Compare with
 * logs/hyperos/tables/tbl_*.bin (tools/tbl_chk.py).
 */
static int p_tbl_chk;
module_param(p_tbl_chk, int, 0644);
MODULE_PARM_DESC(p_tbl_chk, "K50: checksum the 0x6000/0x67fc/0x6ff8/0x77f4 tuning tables");
static int p_page_dump_post;
module_param(p_page_dump_post, int, 0644);
/* 2026-11-26: 逐描述符对比发现我方 MAIN 150 条里 60 条是完全重复（reg/cnt 与
 * words 都相同）。开着它时 mtk_cq_append() 跳过这类重复描述符，
 * 计数器 rubens_dedup_skip 记录跳过条数（compose 末尾打 RUBENS-DEDUP）。 */
int rubens_p_dedup_cq;
module_param_named(p_dedup_cq, rubens_p_dedup_cq, int, 0644);
MODULE_PARM_DESC(p_dedup_cq, "K50: skip duplicate CQ descriptors (identical reg/cnt and words)");
unsigned long rubens_dedup_skip;
/* Round 28: 坏 boot（P1 主链首帧就不完成）的自动取证开关。
 * p_stall_dump=N 表示"本 boot 至今一次 FRAME_DONE 都没有、且已经来了 N 个
 * FRAME_START"时，自动打印一次 CQ/TG/MOD 状态并做一次整页快照。
 * 这样每次 boot 只有真正坏掉的那次才产生 dump（好 boot 不刷屏），
 * 不必再靠运气连跑很多次才抓到坏 boot 的寄存器现场。 */
static int p_stall_dump;
/* K50: 好 boot 对照快照——第 N 个 FRAME_START 时也强行 dump 一次同样的现场。 */
static int p_snap_sof = 0;
int p_selfheal = 0;
module_param(p_selfheal, int, 0644);
MODULE_PARM_DESC(p_selfheal, "auto recover a stalled stream by replaying stream_off/on (default 0)");
module_param(p_snap_sof, int, 0644);
MODULE_PARM_DESC(p_snap_sof, "dump stall snapshot at Nth FRAME_START (0=off)");
module_param(p_stall_dump, int, 0644);
MODULE_PARM_DESC(p_stall_dump,
		 "dump CQ/TG/MOD state + page snapshot at the Nth FRAME_START with no FRAME_DONE yet (0 = off)");
static int p_stall_sof = 6;
module_param(p_stall_sof, int, 0644);
MODULE_PARM_DESC(p_stall_sof, "FRAME_START count that trips p_stall_dump (default 6)");

/* K50 Round 86: 卡住时只重启 CQ 引擎（disable THR0 -> 重写 base/size -> enable），
 * 不动 vb2 队列、不重新 REQBUFS——用来区分"引擎内部状态坏了"与"DMA 侧坏了"。
 * 0=off(默认), 1=每 p_stall_sof 个无完成的 FRAME_START 重启一次。 */
static int p_cq_restart;
module_param(p_cq_restart, int, 0644);
MODULE_PARM_DESC(p_cq_restart,
		 "1 = restart CQ engine when frames stop completing (default 0)");
static atomic_t rubens_c_cq_restart = ATOMIC_INIT(0);
/* Round 28b: M1（TG 不起扫）取证。M1 的坏 boot 一个 SOF 都不来，p_stall_dump 的
 * "第 N 个 FRAME_START"判据永远不触发，所以要靠时间：STREAMON 之后
 * p_stall_nosof 毫秒内 sof_count 仍然为 0，就打一次寄存器现场。
 * 0 = 关闭（默认）。 */
static int p_stall_nosof;
module_param(p_stall_nosof, int, 0644);
MODULE_PARM_DESC(p_stall_nosof,
		 "dump TG/CQ state if no FRAME_START arrives within this many ms of stream-on (0 = off)");

static int p_pll_dump;
module_param(p_pll_dump, int, 0644);
MODULE_PARM_DESC(p_pll_dump,
	"K50: 1 = dump D-PHY PLL / SENINF status on first SOF (for good/bad boot comparison)");

static int p_pll_dump_done;

static void rubens_pll_dump(void)
{
	void __iomem *dphy, *seninf;
	u32 v;
	int i;

	dphy = ioremap(0x11e40000, 0x2000);
	seninf = ioremap(0x1a010000, 0x10000);
	if (!dphy || !seninf) {
		pr_info("RUBENS-PLL ioremap fail dphy=%p seninf=%p\n", dphy, seninf);
		if (dphy) iounmap(dphy);
		if (seninf) iounmap(seninf);
		return;
	}
	/* D-PHY PLL status (per-lane) */
	pr_info("RUBENS-PLL dphy@0x11e40000\n");
	for (i = 0; i < 4; i++) {
		u32 base = i * 0x1000;
		v = readl_relaxed(dphy + base + 0x100);
		pr_info("RUBENS-PLL  lane%d +0x100=0x%08x", i, v);
		v = readl_relaxed(dphy + base + 0x104);
		pr_info("RUBENS-PLL  lane%d +0x104=0x%08x", i, v);
		v = readl_relaxed(dphy + base + 0x108);
		pr_info("RUBENS-PLL  lane%d +0x108=0x%08x", i, v);
	}
	/* Common D-PHY status */
	v = readl_relaxed(dphy + 0x2000);
	pr_info("RUBENS-PLL  dphy+0x2000=0x%08x", v);
	v = readl_relaxed(dphy + 0x2004);
	pr_info("RUBENS-PLL  dphy+0x2004=0x%08x", v);
	/* SENINF top */
	pr_info("RUBENS-PLL seninf@0x1a010000\n");
	for (i = 0; i < 4; i++) {
		u32 base = i * 0x1000;
		v = readl_relaxed(seninf + base + 0x100);
		pr_info("RUBENS-PLL  seninf%d +0x100=0x%08x", i, v);
		v = readl_relaxed(seninf + base + 0x104);
		pr_info("RUBENS-PLL  seninf%d +0x104=0x%08x", i, v);
		v = readl_relaxed(seninf + base + 0x108);
		pr_info("RUBENS-PLL  seninf%d +0x108=0x%08x", i, v);
		v = readl_relaxed(seninf + base + 0x110);
		pr_info("RUBENS-PLL  seninf%d +0x110=0x%08x", i, v);
	}
	/* SENINF CSI2 RX */
	v = readl_relaxed(seninf + 0x8000);
	pr_info("RUBENS-PLL  csi2rx+0x00=0x%08x", v);
	v = readl_relaxed(seninf + 0x8004);
	pr_info("RUBENS-PLL  csi2rx+0x04=0x%08x", v);
	iounmap(dphy);
	iounmap(seninf);
}

MODULE_PARM_DESC(p_page_dump_post,
		 "N>0: snapshot outer+inner pages after the Nth FRAME_START dispatch, printed from a workqueue");
/*
 * Round 32: stage-by-stage view of the P1 handshake via the vendor debug port.
 * mtk_cam_dump_topdebug_rdyreq() (mtk_cam-raw_debug.c:463) documents the
 * encoding:
 *   DBG_SET = SNAPSHOT_SEL[23:16] | DEBUG_TOP_SEL[15:12] |
 *             DEBUG_SEL[11:8] | DEBUG_MOD_SEL[7:0]
 *   DEBUG_SEL 0x0..0x6 = request group 1..7, 0x8..0xe = ready group 1..7,
 *             0xf = latched events;  DEBUG_MOD_SEL 1 = rdyreq_dbg_data.
 * The per-module REQ/RDY_STAT registers (0x340..0x374) only cover the top
 * level (MOD0/2/3/5/6); this port is the only read-only way to see which
 * *internal* P1 stage requests data and which one never becomes ready.
 * The ULTRA/PREULTRA halt masks are printed with it, because a halted module
 * never requests and a stray halt bit is indistinguishable from "P1 was
 * never started".  Only DBG_SET (a debug mux) gets written.
 */
static int p_dbgport;
module_param(p_dbgport, int, 0644);
MODULE_PARM_DESC(p_dbgport,
		 "N>0: dump the P1 rdyreq debug port (15 groups, RAW+YUV) plus the ULTRA/PREULTRA halt masks for the first N FRAME_STARTs, from a workqueue");
/*
 * Round 23: the SOF worker drops every FRAME_START while
 * raw_dev->vf_en == 0 (mtk_cam-ctrl.c: "skip sof event when vf off").
 * The vendor raises it out of band from mtk_cam_req_seninf_change(); this
 * port cannot run that path, and p_ccdvf (the only other site that sets it)
 * got there by patching libccd's composed CQ and collapsed the machine
 * (bus hang -> watchdog reset).  Raising the flag alone is out of band and
 * touches no CQ byte - it only lets the per-frame SOF reach
 * mtk_camsys_raw_frame_start() -> composed buffer -> apply_cq(), which is
 * the only way the CQ engine ever reloads mid-stream.
 */
static int p_vf_en;
module_param(p_vf_en, int, 0644);
/* K50 Round 65: vendor keeps TG_VFDATA_EN *low* while the initial CQ runs and
 * raises it only from stream_on(), after initial_cq_done and after the DB
 * reload (enable_tg_db(0/1) + toggle_db).  Our apply_cq() used to raise it
 * before REG_CTL_START, i.e. the TG started on a table the CQ had not yet
 * written and the frame-end DB reload then restored a stale bank - which is
 * exactly the "grab one frame then TG_IDLE forever" signature.  0 =
 * vendor order (leave VF to p_vendson / stream_on).
 */
static int p_vf_pre = 1;
module_param(p_vf_pre, int, 0644);
/* K50 Round 65b: our replayed TG block carries TG_VF_CON = 0x00000001 while the
 * vendor initial table carries 0 (dump_vfirst_1 MAIN desc #0:
 * 06010011 00000000 0fa00000 08d00000).  p_vf_pre=0 alone does not fix the
 * ordering because the CQ itself programs 0x704 when it executes, i.e. the TG
 * still starts before the rest of the table has landed.  >=0 appends an
 * explicit REG_TG_VF_CON descriptor with this value; use 0 together with
 * p_vf_pre=0 p_vendson=1 to reproduce the vendor sequence exactly.
 */
static int p_vf_cq = -1;
module_param(p_vf_cq, int, 0644);
/*
 * K50 Round 44: the vendor turns TG_VFDATA_EN on inside stream_on(1), which the
 * CQ-done handler calls only while raw_dev->sof_count == 0.  This port writes
 * TG_VFDATA_EN from apply_cq() instead, so SOFs start before the first CQ-done,
 * initial_cq_done is never set and the vendor stream_on(1) sequence
 * (enable_tg_db -> toggle_db -> SCQ period -> VFDATA -> vf_en=1) never runs.
 * p_vendson=1 suppresses the early VFDATA_EN write and calls the real
 * stream_on(dev, 1) once, 60 ms after the initial apply.  Use with p_vf_en=0.
 */
static int p_vendson;
module_param(p_vendson, int, 0644);
MODULE_PARM_DESC(p_vendson, "1 = let the vendor stream_on(1) sequence turn on TG_VFDATA_EN (one shot, 60 ms after the initial apply); use with p_vf_en=0");
/* K50 Round 65b: the vendor raises VF only after initial_cq_done == 1, i.e.
 * after the CQ engine has actually finished executing the first table.  A
 * blind 60 ms delay can still fire before that.  >0 waits up to this many ms
 * for CAMCTL_CQ_THR0_DONE_ST in REG_CTL_RAW_INT6_STAT before running the
 * sequence (0 = old behaviour, fire immediately).
 */
static int p_vendson_wait = 120;
module_param(p_vendson_wait, int, 0644);

static struct delayed_work rubens_vendson_work;
static struct mtk_raw_device *rubens_vendson_dev;
static bool rubens_vendson_inited;
static void rubens_vendson_work_fn(struct work_struct *w);
/* Round 29 (plan A): re-trigger the CQ engine on every FRAME_START.
 * Round 27/28 proved the composed CQ is executed (486/522 words match the
 * latched page) but only ever armed twice per stream: the driver has no
 * per-frame CQ handshake, so the engine never sees a second START and
 * MOD_REQ stays 0 forever.  1 = after each dispatched FRAME_START, clear
 * the pending CQ_THR0_DONE status, re-assert the THR0 enable and ring
 * REG_CTL_START again with the last composed table. */
static int p_cq_rearm;
module_param(p_cq_rearm, int, 0644);

/* Round 36: explicit REG_CTL_RAWI_TRIG (0x00c0) kick, 0 = leave it alone.
 * vendor only triggers raw input on the m2m / time-shared paths; this is the
 * one remaining "start the input side" lever the online path never touches.
 */
static int p_rawi_trig;
module_param(p_rawi_trig, int, 0644);
static dma_addr_t rubens_last_cq_main;
static u32 rubens_last_cq_size;
static unsigned int rubens_cq_rearm_cnt;
MODULE_PARM_DESC(p_vf_en,
		 "1: raise raw_dev->vf_en in apply_cq (no CQ patching) so per-frame SOF is not dropped");
/*
 * Round 19 discovery: feature_pending has NO userspace entry on this machine
 * (the V4L2 private ctrls are unreachable), so every experiment so far has
 * run feature=0 (pure online).  Give the knob a module parameter so the
 * "change the path" dimension (OFFLINE_M2M=0x100 / PURE_OFFLINE_M2M=0x200)
 * can be exercised for the first time.  -1 = vendor default (0).
 */
/*
 * K50 2026-11-29: bad boots show FBC_R1A ring CNT=3 / WCNT=0 (illegal;
 * normal is CNT=0/WCNT=3) already at sof=1 and it stays there forever.
 * Our FBC clear lives INSIDE the SUB CQ (raw+0x2c00 22 words), so if the
 * engine refuses to consume a CQ while the ring is in an illegal state we
 * deadlock.  p_fbc_preclear=1 writes the ring clear out of band on the
 * first apply_cq(), before the engine is armed, to break that deadlock.
 * Default 0 = unchanged behaviour (single-variable A/B).
 */
static int p_fbc_preclear;
module_param(p_fbc_preclear, int, 0644);
static int p_fbc_reclear;
module_param(p_fbc_reclear, int, 0644);
MODULE_PARM_DESC(p_fbc_reclear,
	"1 = clear FBC ring on every apply_cq (not just initial)");
MODULE_PARM_DESC(p_fbc_preclear,
		 "K50: out-of-band FBC_R1A ring clear at first apply_cq (0=off,1=on)");

static int p_feature = -1;
module_param(p_feature, int, 0644);
MODULE_PARM_DESC(p_feature,
		 "override pipe->feature_pending (e.g. 0x100 offline m2m; -1 = vendor default)");
/* 1 = append the curated statistics table into libccd's SUB table
 * (REG_CQ_SUB_THR0_*_2, which executes after the main table) instead of the
 * main table (REG_CQ_THR0_*), whose appends get shadowed. */
static int p_substats = 1;
module_param(p_substats, int, 0644);
/*
 * REG_CTL_SW_PASS1_DONE (raw_base + 0xc8) written by the per-frame SUB table.
 * CAMSYS_IRQ_FRAME_DONE (irq_type 8) is raised ONLY from SW_PASS1_DON_ST, so
 * this register must keep SW_DONE_SAMPLE_EN (BIT(8)) set.  The vendor programs
 * SW_DONE_SAMPLE_EN | subsample_ratio (0x100 for the non-subsample case) - see
 * vendor unit_test/mtk_cam_ut-cam.c:116 and subsample_enable().  Writing 0
 * (what this table used to do) clears the enable and FRAME_DONE is never
 * emitted.  -1 = leave the register untouched.
 */
static int p_swpass1;
module_param(p_swpass1, int, 0644);
/* CAMCTL head word at raw+0x008. The "vendor ground truth" head our composer
 * encodes uses 0x5ffffc; libccd (the vendor composer that actually completes
 * frames) writes 0. */
static int p_head2 = 0x5ffffc;
module_param(p_head2, int, 0644);
/* REG_CAMCTL_FBC_RCNT_INC (raw+0x0a4).  GROUND TRUTH: the vendor's captured
 * steady-state per-frame CQ (logs/hyperos/tables/cq_template.txt, entry 150)
 * writes 0x000007f9 every frame -- bit0 is CAMCTL_IMGO_R1_RCNT_INC, i.e. the
 * IMGO R1 ring gets one buffer credit per frame.  We used to write 0x7f8,
 * which leaves bit0 clear: IMGO then never becomes "ready" (MOD5_RDY bit0
 * stayed 0 while every vendor sample has it set) and the P1 output stage has
 * nowhere to drain, so the frame never completes.
 * 0x7f9 = 0x7f8 | CAMCTL_IMGO_R1_RCNT_INC. */
static int p_fbc_rcnt = 0x7f9;
module_param(p_fbc_rcnt, int, 0644);
/* K50 2026-11-26: how many times per frame we emit the 0x00a4
 * (REG_CAMCTL_FBC_RCNT_INC) write -- 1 in MAIN + 1 in SUB today.
 * The vendor steady-state CQ (HyperOS fdump, fd_4725) contains **no**
 * 0x00a4 descriptor at all, while we write it twice per frame; if the
 * register really increments an FBC ring counter, that is a 2x drift.
 *   2 = keep historical behaviour (default, unchanged)
 *   1 = MAIN only
 *   0 = emit none (vendor-faithful per fdump)
 */
static int p_fbc_inc = 2;
module_param(p_fbc_inc, int, 0644);
MODULE_PARM_DESC(p_fbc_inc, "K50: number of 0x00a4 FBC_RCNT_INC writes per frame (0/1/2)");
/* K50: rewrite the TG grab window (REG_TG_SEN_GRAB_PXL/GRAB_LIN, raw+0x708/
 * 0x70c) from the streaming format instead of replaying the vendor
 * photo-scenario values carried in rubens_kcq_vals[].  1 = on, 0 = replay
 * verbatim (A/B).  p_tg_grab_w/p_tg_grab_h != 0 force an explicit window. */
/* 1 = rebuild the P1 (CAMCTL) window/size words that our curated table
 * carries with the MIUI photo geometry (4640x3472): 0x2308, 0x231C, 0x236C
 * and 0x2410.  A P1 window larger than the TG frame would stop P1 from ever
 * completing a frame. */
static int p_p1_geo = 1;
module_param(p_p1_geo, int, 0644);
MODULE_PARM_DESC(p_p1_geo,
		 "1 = rebuild 0x2308/0x231C/0x236C/0x2410 for stream geometry");
static int p_geom_auto = 1;
static int p_geom2180;
module_param(p_geom2180, int, 0644);
MODULE_PARM_DESC(p_geom2180, "K50: rewrite the 0x2180 block from the streaming format (default 0; that block is read-only status)");

static int p_geom_inner = 1;
/* K50: force REG_TG_PATH_CFG.TG_DB_LOAD_DIS (bit8) so the TG never reloads its
 * configuration from the shadow bank at frame start.  The shadow bank starts
 * as 0xFFFF garbage and we only mirror the geometry into it, so a DB load can
 * hand the TG an invalid frame descriptor.  1 = disable the DB load. */
static int p_dbdis;
module_param(p_dbdis, int, 0644);
MODULE_PARM_DESC(p_dbdis, "K50: set TG_PATH_CFG.TG_DB_LOAD_DIS in both banks");
module_param(p_geom_inner, int, 0644);
MODULE_PARM_DESC(p_geom_inner, "K50: mirror geometry into the shadow bank");
module_param(p_geom_auto, int, 0644);
MODULE_PARM_DESC(p_geom_auto,
		 "K50: rewrite the size-dependent geometry words (0x884/0x1004/0x940/0x1040+52) from the streaming format");

static int p_tg_grab = 1;
module_param(p_tg_grab, int, 0644);
MODULE_PARM_DESC(p_tg_grab, "1 = rewrite TG grab pxl/lin from the stream format");
static int p_tg_grab_w;
module_param(p_tg_grab_w, int, 0644);
MODULE_PARM_DESC(p_tg_grab_w, "force TG grab width (0 = use format width)");
static int p_tg_grab_h;
module_param(p_tg_grab_h, int, 0644);
MODULE_PARM_DESC(p_tg_grab_h, "force TG grab height (0 = use format height)");
/* K50: TG_SEN_MODE pixel-mode field (bits[11:4], libccd "w2").  The working
 * cam_cap reference on this device ran CAMSV_TG_SEN_MODE.DBL_DATA_BUS = 2
 * with route_pix_mode = 2, while the vendor photo CQ table (and libccd's
 * w2=1) gives RAW TG_SEN_MODE bits[5:4] = 1.  With the TG at 2 pixels per
 * clock against a 4-ppc stream the TG only counts 960 "pixels" per line
 * (REG_TG_FRMSIZE_ST = 0x03c00001) and never completes a frame.  0 = replay
 * the table value verbatim. */
static int p_tg_sen;
module_param(p_tg_sen, int, 0644);
MODULE_PARM_DESC(p_tg_sen, "force TG_SEN_MODE word (0 = vendor table value)");
/* K50: the UFE_R1 crop block (raw+0x0c40) carries the vendor photo geometry
 * in beat units: word0 = (w/ppc - 1) << 16 (4640 @ 2ppc -> 0x090f = 2319),
 * word1 = (h - 1) << 16 (3472 -> 0x0d8f).  Replayed verbatim it crops a
 * 4640x3472 window out of a 1920x1080 stream.  p_ufe_mode = 1 rebuilds the
 * two words for the streaming format (2 beats/px convention like CRP),
 * 2 = skip the block, 0 = replay verbatim. */
static int p_ufe_mode;
module_param(p_ufe_mode, int, 0644);
MODULE_PARM_DESC(p_ufe_mode, "1 = rebuild UFE_R1 crop for stream geometry");
/* ULC (MOD6_EN bit3, the vendor default) writes LTMSO/TSFSO/FLKO/UFEO.  The
 * composer sets a real base for the first three but leaves UFEO_R1 (0x4d60)
 * at 0.  1 = give UFEO a stats buffer like the other ULC outputs. */
static int p_stat_ufe;
module_param(p_stat_ufe, int, 0644);
MODULE_PARM_DESC(p_stat_ufe, "1 = also point UFEO_R1 (0x4d60) at the stats buffer");
/* K50 test39: apply_cq(initial) found REG_CTL_RAW_INT_EN reading back 0 even
 * though the composed CQ table carries a 26-value INT block at raw+0x100
 * (descriptor ctrl=0x18190100).  Force the VS/SOF/PASS1 enables out-of-band. */
static int p_force_inten = 1;
module_param(p_force_inten, int, 0644);
MODULE_PARM_DESC(p_force_inten, "1 = force RAW INT_EN/INT6_EN/INT7_EN at initial apply");
/* K50 Round 41: the composed INT block at raw+0x100 left INT2_EN (0x110) at 0
 * while libccd writes 0x100 = AFO_DONE_ST there.  Masked, the IRQ handler can
 * never report AFO completion, so "we never see irq_type 4" said nothing about
 * the hardware.  Vendor value by default; 0 restores the old masking. */
static int p_int2_en = AFO_DONE_ST;
module_param(p_int2_en, int, 0644);
MODULE_PARM_DESC(p_int2_en, "INT2_EN (0x110) value in the composed CQ, vendor=0x100 AFO_DONE");
static int p_inten_val;
module_param(p_inten_val, int, 0644);
MODULE_PARM_DESC(p_inten_val, "K50: nonzero overrides RAW INT_EN (0x100) written by the CQ; vendor HW default is 0x044fffc1");
/* K50 Round 89: vendor fdump CQ tables have ZERO descriptors at 0x100 (the
 * whole INT_EN/INT6_EN/INT7_EN block).  INT enables are out-of-band only.
 * When 1, skip all 0x100 CQ writes (MAIN 5 words + SUB 27 words + YUV 19).
 * p_force_inten=1 keeps the enables asserted via direct writel. */
int rubens_p_inten_vendor;
module_param_named(p_inten_vendor, rubens_p_inten_vendor, int, 0644);
MODULE_PARM_DESC(p_inten_vendor,
	"K50: 1 = skip all CQ 0x100 INT_EN writes (vendor has none; rely on p_force_inten)");
static int p_hidden;
module_param(p_hidden, int, 0644);
MODULE_PARM_DESC(p_hidden, "K50: 1 = append the vendor-only 0x60..0xA8 hidden register block (values captured from HyperOS live stream)");
/* 1 = re-assert MOD5/MOD6 DCM_DIS (0xfff/0x7ffff) on every apply instead of
 * leaving the DCMs enabled the way reset() does on its way out.  The module
 * RDY_STAT bit0 (IMGO) is never set, which fits a module whose clock gate
 * never wakes. */
static int p_dcm;
module_param(p_dcm, int, 0644);
/* 1 = point the ULC input DMAs (BPCI_R1/R2/R3, AAI_R1, RAWI_R6) at valid
 * buffers; 2 = also PDI_R1, CACI_R1, CQI_R1..R4 (the full vendor input group).  MOD6_REQ bit3 = 1 while MOD6_RDY bit3 = 0 forever: the ULC
 * controller requests the bus and is never granted, and its per-input
 * cmd_data_cnt (dbg ports 0x511..0x518) stays 0 - the ULC never issues a
 * single command.  The vendor libccd programs these bases out-of-band
 * (they are absent from every CQ table we decoded), so an unconfigured
 * ULC input DMA is the prime suspect for the stall. */
static int p_ulc_in;
module_param(p_ulc_in, int, 0644);
static int p_ulc_fill;
module_param(p_ulc_fill, int, 0644);
MODULE_PARM_DESC(p_ulc_fill, "byte pattern for the ULC/RAWI input scratch (0 = zeros)");
/* K50 test39: the same non-landing applies to the TG grab window (test38 read
 * GRAB_PXL/LIN as 0xffff0000).  Force the streaming window out-of-band. */
static int p_force_tg = 1;
module_param(p_force_tg, int, 0644);
MODULE_PARM_DESC(p_force_tg, "1 = force TG grab pxl/lin at initial apply");
/* K50 test40: test39 showed the CQ table's TG block clears TG_SEN_MODE's
 * CMOS_EN on the 2nd apply (read back 0x00000000 while the vendor value
 * 0x06010011 has bit0 set), so the TG stops grabbing after one frame and
 * RAW REQ stays 0.  1 = re-assert CMOS_EN/VFDATA_EN (and the INT enables)
 * after EVERY apply, not just the first, so the out-of-band write wins
 * against the CQ table's replay. */
int p_force_all = 1;
module_param(p_force_all, int, 0644);
MODULE_PARM_DESC(p_force_all, "1 = force TG CMOS_EN/VFDATA_EN + INT_EN on every apply");
/* K50: measured on rubens (kernel 7.2.0-gb9612ee4963b) — after a stream the
 * CQ block reads CQ_EN=0x00100014 (SCQ_EN only, from initialize()),
 * CQ_THR0_CTL=0x11 (initialize()'s IMMEDIATE|EN), SCQ_START_PERIOD=0xffffffff
 * (initialize()'s default) and INT6/INT7_EN=0.  Those four are exactly what
 * stream_on() writes, and stream_on() is only reachable from
 * mtk_cam_stream_on() <- the CQ-done handler, i.e. it needs a CQ engine that is
 * already running (chicken-and-egg).  With PERIOD=0xffffffff the SCQ engine
 * never ticks, so CTL_CQ_THR0_START loads the descriptor base but nothing is
 * ever fetched: MOD5_EN stays 0, INT6 never rises.  This block arms the SCQ
 * engine out of band inside apply_cq() so the trigger at the end has something
 * to trigger. */
static int p_force_scq = 1;
/* K50 Round 48: after enabling INT6 (CQ_THR0_DONE) read the STAT back
 * immediately.  If it is already 1, the CQ engine DID produce the done
 * and something else consumed it; if it stays 0 the engine never started.
 */
static int p_cqdone_probe;
module_param(p_cqdone_probe, int, 0644);
MODULE_PARM_DESC(p_cqdone_probe, "read INT6_STAT right after enabling INT6_EN (0=off,1=on)");
/* K50 Round 91: the CQ engine only reported SETTING_DONE once although
 * apply_cq() re-armed it every frame (cq_apply=4, irq_type 1 = 1).  If the
 * CQ_THR0_DONE status is sticky, the engine may refuse a new THR0 start.
 * 1 = write-1-clear INT6_STAT.CQ_THR0_DONE_ST in the CQ-done branch.
 */
static int p_cqd_clr;
module_param(p_cqd_clr, int, 0644);
MODULE_PARM_DESC(p_cqd_clr, "1 = clear INT6_STAT.CQ_THR0_DONE_ST in the IRQ handler");
module_param(p_force_scq, int, 0644);
MODULE_PARM_DESC(p_force_scq, "1 = arm SCQ (period/THR0/INT6/INT7) inside every apply");
/* K50 Round 47: REG_CQ_EN reads back 0x00100014 right after reset (page33a
 * 49.96s and page33w 187.5s both show it before any descriptor ran), i.e.
 * SCQ_EN(BIT20) + BIT(4) + BIT(2).  BIT(4) is CQ_DB_EN in the vendor header,
 * and the vendor's initialize() carries a commented-out
 * "writel_relaxed(0x100010, REG_CQ_EN)" right beside its SCQ_EN arm.  If
 * CQ_DB_EN arms a double-buffered CQ, the engine may consume one bank and then
 * wait for a CTL_DB_EN load edge, which would explain "5 completions then
 * silence" (page33a: 49.964..50.088 then 31 rearms with int6=0).
 * 0 = leave the reset default, 1 = clear CQ_DB_EN, 2 = set it.
 */
static int p_cq_db;
module_param(p_cq_db, int, 0644);
MODULE_PARM_DESC(p_cq_db, "0 = leave REG_CQ_EN as reset left it, 1 = clear CQ_DB_EN(BIT4), 2 = set it");
/* 1 = aim the CAM_YUV ORIDMA outputs at the V4L2 main-stream buffer
 * (main_buf->daddr) instead of the internal 32 MB scratch, so the image the
 * block produces is actually visible to userspace. libccd does exactly this. */
static int p_yuv_vb2;
module_param(p_yuv_vb2, int, 0644);
/* 1 = zero the CAM_YUV scratch at the start of every compose, so a stale
 * write from an earlier frame cannot masquerade as fresh CAM_YUV output. */
static int p_yuv_clr;
module_param(p_yuv_clr, int, 0644);
/* K50 test61: MOD6_RDY on page34a is 0x001affff -- bits 16 (CQI_R2) and 18
 * (CQI_R4) are the only two lanes stuck at REQ=1/RDY=0, and vendor reset()
 * ORs 0x78000 into MOD6_EN with the comment "enable CQI_R1 ~ R4 before reset"
 * (bit15..18 = CQI_R1..R4).  A CQI fetch engine whose BASE register is still 0
 * can never complete its read, and the CQ execution stage waits on those
 * fetches -- so SETTING_DONE stays rare and nothing downstream runs.  1 = point
 * all four CQI bases (outer + inner banks) at one zeroed scratch so every
 * fetch is at least addressable. */
/* K50 (12-07): the CAM_YUV bank has its own CQI fetch engines (page 5
 * 0x4410/0x4480/0x44f0/0x4560).  The vendor programs those bases
 * out-of-band - they are absent from every decoded CQ table - and without
 * them CQI_R2..R4 stay REQ=1/RDY=0 and the YUV pipeline never completes. */
static int p_cqi_yuv;
module_param(p_cqi_yuv, int, 0644);
MODULE_PARM_DESC(p_cqi_yuv,
	"K50: program the CAM_YUV bank CQI fetch-engine bases (page 5 0x4410..0x4560)");

static int p_cqi_base;
module_param(p_cqi_base, int, 0644);
/* test62: vendor NEVER writes REG_FRAME_SEQ_NUM (0x4994) or the words behind it
 * (0x4998..0x49c0, unnamed in every header) - the only writes we have are our own
 * (12-word CQ block in MAIN+SUB tables, plus the test53 out-of-band trio
 * 0x4968/0x4980/0x4994, where 0x4980 is really RZH1N2TBO_R3_BASE).  Constantly
 * forcing seq=1 is the most plausible reason REG_FRAME_SEQ_NUM freezes at 1.
 * p_fseq_write defaults to 0 = vendor behavior (never write).  FSEQ=1 restores
 * the legacy table. */
static int p_fseq_write;
module_param(p_fseq_write, int, 0644);
/* test63: 1 = program REG_FHO_R1_BASE (0x4930) with the zeroed 0x100
 * scratch; 2 = do that AND restore the legacy 0x4980/0x4968 writes
 * (callback says 0x4980 is RZH1N2TBO_R3_BASE, so 2 is the "both"
 * variant); 3 = legacy writes only. Vendor programs none of these.
 */
static int p_fho_base;
module_param(p_fho_base, int, 0644);
/* test63: 0x4968 (unnamed in every header) and 0x4980 (really
 * REG_RZH1N2TBO_R3_BASE) were emitted by the CQ tables as an "FHO info
 * pointer" on a theory.  No vendor table writes either offset, so making them
 * opt-in leaves the default path byte-for-byte vendor-like.
 * 0 = do not emit (default), 1 = emit the legacy FHO handshake descriptors. */
static int p_fho_cq;
module_param(p_fho_cq, int, 0644);
/* 1 = one-shot sweep of the raw and YUV register pages for any register whose
 * value equals rubens_yuv_dma (0x3f0000000), to name the engine that writes the
 * CAM_YUV scratch.  Prints RUBENS-SRC lines once. */
static int p_findsrc;
module_param(p_findsrc, int, 0644);
static bool rubens_findsrc_done;
/* 1 = copy the CAM_YUV scratch (which the block demonstrably fills every frame)
 * into the main-stream V4L2 buffer at compose time, so the delivered frame
 * carries the image even though the ORIDMA destination register does not
 * appear to steer the write.  One frame behind by construction. */
static int p_yuv_copy;
module_param(p_yuv_copy, int, 0644);
/* 1 = instead of copying, fill the main-stream vbuf with 0x5a - tells whether
 * vb2_plane_vaddr() really is the buffer that reaches the delivered file. */
static int p_yuv_pat;
module_param(p_yuv_pat, int, 0644);

/* defined further down; the copy helper needs them */
static void *rubens_yuv_va;
static dma_addr_t rubens_yuv_dma;
static int p_copy_kb;

/*
 * Safe CAM_YUV frame copy.  Called from mtk_cam_req_return_pipe_buffers() while
 * the vb2 buffer is still queued, so the destination is guaranteed valid.  This
 * is deliberately NOT run from the IRQ thread: doing that wrote into buffers
 * whose pages had already been freed during stream teardown ("Unable to handle
 * kernel paging request", WnR=1, __pi_memcpy_generic from mtk_thread_irq_raw).
 */
void rubens_yuv_frame_copy(struct vb2_buffer *vb)
{
	void *dst;
	size_t sz;

	/*
	 * Bring-up only, and only for the kernel-composer fallback.  With the
	 * libccd composer (p_kcq=0) libccd's ORIDMA writes the V4L2 buffer
	 * directly - exactly like stock - so this must never touch it.
	 * rubens_yuv_va is allocated in mtk_cam_compose_raw_cq(), which is only
	 * reached with p_kcq=1, but require p_kcq here too so the copy cannot
	 * run on the stock path even if p_yuv_copy is set.
	 */
	if (p_kcq || !p_yuv_copy || !rubens_yuv_va || !vb || !vb->num_planes)
		return;
	dst = vb2_plane_vaddr(vb, 0);
	sz = vb2_plane_size(vb, 0);
	if (!dst || !sz)
		return;
	if (sz > SZ_32M)
		sz = SZ_32M;
	if (p_copy_kb && (size_t)p_copy_kb * 1024 < sz)
		sz = (size_t)p_copy_kb * 1024;
	memcpy(dst, rubens_yuv_va, sz);
	pr_info_ratelimited("RUBENS-YUV frame copy: %zu bytes src0=%08x dst=%px\n",
			    sz, ((u32 *)rubens_yuv_va)[0], dst);
}
EXPORT_SYMBOL_GPL(rubens_yuv_frame_copy);
/* saved at compose time so the IRQ (where the scratch actually holds the frame)
 * can copy it into the buffer that will be delivered. */
static void *rubens_mb_va;
static size_t rubens_mb_sz;
static u32 rubens_last_sof;
/* ring of main-stream buffers seen at compose time; the synthetic completion
 * dequeues the oldest queued one, so filling all of them guarantees the
 * delivered frame carries the image. */
#define RUBENS_MB_RING 8
static void *rubens_mb_ring[RUBENS_MB_RING];
static int rubens_mb_n;
static u64 rubens_last_copy_ns;
/* bytes per buffer for the p_yuv_copy==2 ring fill (0 = whole buffer) */
static int p_copy_kb = 512;
module_param(p_copy_kb, int, 0644);
/*
 * 1 (default) = also replay the statistics-scenario blocks our curated table
 * carries (offsets >= 0x1040: AA/AF windows, histogram/LSC tables, the
 * 0x49f0/0x4b50/0x4c00/0x4cb0/0x4d30/0x4df0 stat size blocks, and the 0x2840
 * AA table).  0 = replay only 0x700..0x1000 (the image/TG blocks libccd also
 * writes), which is what libccd's own table looks like - used to test whether
 * the stat blocks are what stops the image path completing.
 */
static int p_statcfg = 1;
module_param(p_statcfg, int, 0644);
/*
 * 1 (default) = in CCD mode re-apply the curated statistics table to the raw
 * registers at apply/CQ-done (rubens_stats_arm).  That replay writes ~335
 * registers including the AA/AF window blocks, which are also part of
 * libccd's image configuration - so it is a suspect for breaking frame
 * delivery on the CCD path.  0 = leave the registers alone.
 */
/* RUBENS: DO NOT default this on.
 *
 * rubens_stats_arm() replays the whole curated rubens_kcq_tbl straight into the
 * hardware registers from the SOF IRQ path (and re-points the AAHO/AFO/TSFSO/
 * LTMSO/TNCSBO DMA bases at our own stats buffer), i.e. it programs CAM/YUV
 * outputs that the vendor never programs - on top of what libccd already
 * composed. With p_arm=1 a streaming run reproducibly collapses:
 *
 *   [DISP][E][IRQ] DDP_COMPONENT_DSI0: buffer underrun
 *   [DISP][E][IRQ] DDP_COMPONENT_OVL0: frame underflow!
 *   RAW  DMA_ERR: TSFSO_R1/R2 AAHO/AFO/LTMSO/LSCI
 *   YUV  DMA_ERR: TNCSYO_R1 DRZS4NO_R3 RZH1N2TO_R2 YUVO_R1 YUVBO_R1
 *   [cmdq][err] smi hang:0 -> conninfra ... reason=bus hang -> watchdog reset
 *
 * With p_arm=0 the same run shows 0 display errors, 0 DMA_ERR, 0 smi hang and
 * the box stays up. Keep it off; the libccd-composed CQ already carries the
 * statistics DMA setup (AAHO base = stats0+0x80478 etc.).
 */
static int p_arm;
module_param(p_arm, int, 0644);
/*
 * Workaround: with the CAM_YUV/ULC modules enabled the raw never raises
 * pass1-done, so no frame is ever delivered even though the CAM_YUV DMA has
 * written the image.  When set, raise FRAME_DONE on the SOF that follows the
 * CAM_YUV write (the data for the previous frame is complete by then).
 */
static int p_sof_done;
static int p_synth_dbg;
module_param(p_synth_dbg, int, 0644);
MODULE_PARM_DESC(p_synth_dbg, "K50: log synthesised SETTING_DONE events");
static int p_synth_setdone = 1;
module_param(p_synth_setdone, int, 0644);
MODULE_PARM_DESC(p_synth_setdone,
	"K50: when CQ_THR0_DONE never latches, raise SETTING_DONE from FRAME_DONE so the camsys state machine keeps advancing (default 1)");
module_param(p_sof_done, int, 0644);
/* 1 = the arm writes only the statistics blocks (offsets >= 0x2000: AA/AF
 * windows and the 0x49xx/0x4bxx/0x4cxx/0x4dxx size blocks), skipping the
 * TG/image blocks (0x700..0x1198) that libccd already owns. */
static int p_armstat;
module_param(p_armstat, int, 0644);
/* nonzero = OR this value into REG_CTL_MOD6_EN (raw+0x014) after the arm.
 * The ULC engine is bit 3 (0x8). */
static int p_arm_mod6;
module_param(p_arm_mod6, int, 0644);
/*
 * Lowest table offset the CCD-mode statistics append is allowed to write.
 * The append runs at the END of libccd's composed table, so re-writing the
 * TG/image blocks (0x700..0x1000) there overrides libccd's own image setup and
 * kills the stream.  Default 0x2000 = AA/AF windows + statistics size blocks
 * only.  0 = append the whole curated table (old behaviour).
 */
static int p_append_lo = 0x2000;
module_param(p_append_lo, int, 0644);
/* 1 = also emit the vendor SUB2 writes into the paired CAM_YUV page. Only
 * valid once the YUV output DMAs have bases (the vendor MAIN table configures
 * them); with our stats-only raw it makes the YUV block DMA to iova 0. */
static int p_sub_yuv;
static int p_page5_vendor;
module_param(p_page5_vendor, int, 0644);
MODULE_PARM_DESC(p_page5_vendor, "1 = emit vendor page5 (CAM_YUV) descriptors in MAIN table from HyperOS dump");
module_param(p_sub_yuv, int, 0644);
/*
 * 1 = lay the CAM_YUV outputs out as real planes: the first three substituted
 * DMA channels are YUVO_R1 (Y), YUVBO_R1 (U) and YUVCO_R1 (V), so give them
 * base+0, base+Ysize and base+Ysize+Usize (8-bit YUV420).  The remaining small
 * channels (RZH1N2TO/DRZS4NO/ACTSO/TNCSYO) go to the kernel scratch instead, so
 * they cannot overwrite the luma plane - with the old 1 MB-per-channel stride
 * they striped luma every 1 MB ("\ \ \ \" corruption).
 */
static int p_yuv_planar;
module_param(p_yuv_planar, int, 0644);
/*
 * 1 = program the Y/U/V ORIDMA XSIZE/YSIZE/STRIDE from the node format.
 * The vendor page-5 table carries 2400x1436 (XSIZE=0x95f, YSIZE=0x59b), which
 * only fills ~3.4 MB of a 4640x3472 frame - the cause of the hatching/diagonal
 * corruption.  ORIDMA layout: +0x00 base, +0x04 msb, +0x10 XSIZE (=line
 * bytes - 1), +0x14 YSIZE (=lines - 1), +0x18 STRIDE.
 */
static int p_yuv_fixsize;
module_param(p_yuv_fixsize, int, 0644);
/* Bits per pixel the YUV ORIDMA actually packs.  XSIZE/STRIDE are in BYTES, so
 * the vendor's 8-bit assumption (line = w bytes) truncates a 10-bit packed line
 * to 1856 of 2320 pixels.  10 makes the luma line w*10/8 bytes (2900). */
static int p_yuv_bpp = 8;
module_param(p_yuv_bpp, int, 0644);
/* 1 = override the ORIDMA CON0/CON1 words (block +0x20/+0x24) of the three YUV
 * ORIDMA channels for every frame.  Session init leaves them non-zero
 * (YUVBO_R1/YUVCO_R1 0x10000200/0x10800040, YUVDO_R1 0x10000100/0x10400020) and
 * neither libccd's CQ nor the vendor table writes them.  They are the suspected
 * FBC/PAK source of the remaining 2D tile grid.
 * WARNING: mtk_cam-raw.c's CON note records that forcing these to 0 previously
 * stalled the camera DMA and took the display down.  Only enable when a manual
 * device reset is available. */
static int p_yuv_con;
module_param(p_yuv_con, int, 0644);
static uint p_yuv_con0;
module_param(p_yuv_con0, uint, 0644);
static uint p_yuv_con1;
module_param(p_yuv_con1, uint, 0644);
/*
 * 1 = force the YUV ORIDMA format CON registers (descriptor words 7/8/9, at
 * +0x1c/+0x20/+0x24) to 0, i.e. plain linear output - the suspected FBC/PAK
 * tiling (strong ~32-line repeat, only 718 of 3472 rows written) would come
 * from whatever the vendor table programs there.
 */
static int p_yuv_lin __maybe_unused;
module_param(p_yuv_lin, int, 0644);
MODULE_PARM_DESC(p_stats_dump, "1 = periodically dump the raw stats buffer");

/* IMGO (raw image capture) ORIDMA output. The vendor HAL enables this branch
 * only when a raw image stream is requested (config_imgo_branch in libccd);
 * the Android traces we captured were meta/stat-only, which is why 0x4880 read
 * back zero there. Layout reconstructed from libccd config_imgo_branch:
 *   +0x00 BASE, +0x04 BASE_MSB, +0x08 OFST, +0x0c OFST_MSB,
 *   +0x10 XSIZE (= aligned stride - 1), +0x14 YSIZE (= h - 1),
 *   +0x18 STRIDE, +0x1c CONV, +0x20 CON0, +0x24 CON1.
 * The branch also sets CTL_EN bits 13 (0x2000) and 16 (0x10000) and enables
 * IMGO in MOD5_EN (bit0, already set by p_mod5=0x7ff).
 *
 * Result on MT6895 (kernel #261, see isp/raw.md 6m): every register lands
 * correctly and the ORIDMA is enabled, but its SMI counters stay at zero and
 * the capture buffer is never written — the raw pixel path is on-the-fly into
 * the DIP/CAM_YUV on this part, so IMGO is starved. The vendor never programs
 * IMGO either. Kept off by default as a reproducible experiment; /dev/video4
 * cannot deliver frames.
 */
static int p_imgo;
module_param(p_imgo, int, 0644);
/* 1 = also repeat the IMGO block in the per-frame SUB table. */
static int p_imgo_sub = 1;
module_param(p_imgo_sub, int, 0644);
/* CTL_EN value used while p_imgo is on (0x15 = vendor stat-only head). */
static int p_rearm;
module_param(p_rearm, int, 0644);
MODULE_PARM_DESC(p_rearm,
	"1 = rewrite IMGO buffer credit (0x00a4) and FHO ctl (0x4968) on every apply");

static int p_imgo_ctl_en = 0x12015;
module_param(p_imgo_ctl_en, int, 0644);
/* Bits per pixel (0 = derive from the active capture format) and pixel-mode
 * shift (1 = bus 4B, matches the vendor tgo_pxl_mode). */
static int p_imgo_bpp;
module_param(p_imgo_bpp, int, 0644);
static int p_imgo_pxl = 1;
module_param(p_imgo_pxl, int, 0644);
/* Override STRIDE in bytes (0 = compute from w*bpp/8, bus-aligned). The vendor
 * image capture uses XSIZE = bytes_per_line - 1 (0x16a7 for 4640@10bpp) and a
 * separate, larger STRIDE (0x16d0 = 5840); XSIZE is NOT stride-1. */
static int p_imgo_stride;
module_param(p_imgo_stride, int, 0644);
/* Override XSIZE (bytes_per_line - 1). 0 = compute from w*bpp/8. */
static int p_imgo_xsize;
module_param(p_imgo_xsize, int, 0644);
static int p_imgo_conv;
module_param(p_imgo_conv, int, 0644);
static int p_imgo_con0;
module_param(p_imgo_con0, int, 0644);
static int p_imgo_con1;
module_param(p_imgo_con1, int, 0644);
/* PAK (raw packer) control: 1 = write p_pak_val to raw 0x0cc0. */
static int p_imgo_pak = 1;
module_param(p_imgo_pak, int, 0644);
static int p_imgo_pak_val;
module_param(p_imgo_pak_val, int, 0644);

/*
 * CAM_YUV output probe. libccd's config_dm_branch drives a 3-plane YUV output
 * (YUVO_R1/YUVBO_R1/YUVCO_R1 = Y/U/V) through config_yuv_oridmao(), which uses
 * the same 10-word ORIDMA layout as IMGO and takes the base from the frame's
 * output buffers. So the CAM_YUV block does DMA to DRAM. Program every YUV-page
 * ORIDMAO output with a scratch base (small dimensions) so the vendor SUB2 YUV
 * head can be enabled without the previous iova-0 faults, then observe whether
 * the YUV block actually produces data.
 */
extern int p_sofdump;

/* one-shot CAM_YUV ORIDMA dump counter (see mtk_thread_irq_raw) */
static int rubens_yuv_probe_left = 8;

static int p_yuv;
module_param(p_yuv, int, 0644);
static int p_yuv_xsize = 0x0f;
module_param(p_yuv_xsize, int, 0644);
static int p_yuv_ysize = 0x0f;
module_param(p_yuv_ysize, int, 0644);
static int p_yuv_stride = 0x10;
module_param(p_yuv_stride, int, 0644);
/* YUV INT_EN word (vendor SUB2 value is 4 = YUV_DMA_ERR only). Set 7 to also
 * enable YUV_SW_PASS1_DON (bit0) and YUV_PASS1_DON (bit1) so a YUV frame
 * completion is visible in /proc/interrupts. */
static int p_yuv_inten = 4;
module_param(p_yuv_inten, int, 0644);
/* Fine-grained gates for the CAM_YUV per-frame SUB blocks, to bisect which one
 * stalls the bus when p_sub_yuv is set. All default to the vendor behaviour. */
/* K50 (12-07): the YUV window table (0x3780, 54 words) must be in the MAIN
 * table for the window/geometry modules to reach RDY (bit18-19), but adding
 * it to the static table broke the main path.  Emit it from the MAIN builder
 * at runtime instead, gated by this parameter. */
static int p_yuv_win_main = 0;
module_param(p_yuv_win_main, int, 0644);
MODULE_PARM_DESC(p_yuv_win_main,
	"K50: also emit the YUV 0x3780 window table into the MAIN CQ table");

/* K50 (12-10): the vendor YUV page carries a 19-word block at 0x100 whose
 * first word is 0x00000004 (the rest zero).  It is absent from every CQ table
 * we emit and from every driver parameter, so it is emitted here behind a
 * parameter, the same way p_yuv_win_main avoids touching the static table. */
static int p_yuv_0100 = 0;
module_param(p_yuv_0100, int, 0644);
MODULE_PARM_DESC(p_yuv_0100,
	"K50: also emit the vendor YUV page-5 0x100 block into the MAIN CQ table");

static int p_yuv_win = 1;	/* yuv 0x3780 window table */
module_param(p_yuv_win, int, 0644);
static int p_yuv_misc = 1;	/* yuv 0x0060 MISC block */
module_param(p_yuv_misc, int, 0644);
static int p_yuv_ctlen = 1;	/* yuv 0x0000 CTL_EN/EN2/MOD5 block */
module_param(p_yuv_ctlen, int, 0644);
static int p_yuv_en2 = 0x7f;
module_param(p_yuv_en2, int, 0644);
static int p_yuv_mod5 = 0x7ffffff;
module_param(p_yuv_mod5, int, 0644);
/* 1 = also write the twin CAM_YUV bank head (raw_base + 0x20000, 5 words) into
 * the MAIN table.  libccd's raw compose always programs that bank; the SUB
 * table here only does it when p_sub_yuv is set, and SUB execution is itself
 * unproven. */
/* K50 (12-07): the CQ replay overwrites TG_SEN_MODE with the vendor photo
 * value (0x06010011), which clears CMOS_EN/TIME_STP_EN - the comment above
 * notes that without CMOS_EN the TG never grabs again and the pipe stalls
 * (RUBENS-YUVSTALL).  Re-assert the bits on every apply. */
static int p_tg_sen_keep = 0;
module_param(p_tg_sen_keep, int, 0644);
MODULE_PARM_DESC(p_tg_sen_keep,
	"K50: re-assert TG_SEN_MODE CMOS_EN|TIME_STP_EN on every apply");

static int p_yuv_main;
module_param(p_yuv_main, int, 0644);
/* Nonzero: write this to the YUV MOD5/MOD6 DCM_DIS registers (0x310/0x314)
 * before enabling modules, to force sub-module clocks on (a gated sub-module
 * is a candidate cause of the AXI stall that breaks the display). */
static uint p_yuv_dcmd;
module_param(p_yuv_dcmd, uint, 0644);
/* 1 = also program the CAM_YUV output chain (CRP_R9/R10 crop + PAK_R3/R4/R5
 * format) as libccd's config_yuvo1_branch does before the YUVO/YUVBO/YUVCO
 * ORIDMA. Without it the YUV outputs are enabled but never pack/DMA. */
static int p_yuv_out;
module_param(p_yuv_out, int, 0644);
/* 1 = rewrite the CAM_YUV DRZ/CRP geometry+ratio words of the vendor table to
 * the requested w/h at 1:1, exactly as libccd's yuv branch does.  The vendor
 * capture the table came from scaled 2320->1920 (0x059c0780 and the Q16 ratios
 * 0x13555/0x1354e), which desynchronises the ORIDMA when we ask for 2320 and is
 * the cause of the "grid/moire" artefact.  See isp/ghidra/ccd-findings.md
 * round 14. */
static int p_yuv_geom;
module_param(p_yuv_geom, int, 0644);
/*
 * Size-dependent CAM_YUV register words.  Offsets and the shape of each fix are
 * transcribed from libccd's own composed CQ for a 2320x1736 request (compare
 * tmp/r14_ccd_cq1.bin against isp/vendor-yuv-main-photo2.txt): the geometry
 * blocks are the only differences between libccd's CQ and our vendor replay.
 */
/*
 * UFBC bit-stream line size.  mtk_cam-ufbc-def.h:
 *   size = ((width + 63) / 64) * 64;  size = size * bitsPerPixel / 8;
 * This is also the value the driver reports as Bytes per Line for the
 * MTISP_*_UFBC formats (2320@10bpp -> 2368*10/8 = 2960).  We must use it as the
 * ORIDMA XSIZE/STRIDE, because the "bit stream" of an incompressible block is
 * stored uncompressed at this aligned stride.
 */
static u32 rubens_yuv_ufbc_line(u32 w, u32 bpp)
{
	u32 aw = (w + 63) & ~63u;

	return (u32)((u64)aw * bpp / 8);
}

static bool rubens_yuv_geom_fix(u32 *v, u32 off, u32 w, u32 h, int en)
{
	u32 w2 = (w / 2) - 1;

	switch (off) {
	case 0x2540:			/* DRZS8T_R2: crop size + Q16 ratios */
		if (!(en & 1))
			return false;
		v[0] = 0x1f1f0000;
		v[2] = (h << 16) | w;
		v[3] = 0x8000;
		v[4] = 0x8000;
		v[5] = 0;
		v[6] = 0;
		v[7] = 0;
		v[8] = 0;
		return true;
	case 0x25c0:			/* DRZH2N_R2 */
		if (!(en & 2))
			return false;
		v[0] = 0x00050507;
		v[2] = (h << 16) | w;
		v[3] = 0;
		v[4] = 0;
		v[5] = 0;
		v[6] = 0;
		/* libccd keeps 0x00100000 here; zeroing it black-framed the
		 * capture (round 14). */
		v[7] = 0x00100000;
		v[8] = 0;
		return true;
	case 0x2940:			/* PMRG_R2: (h, w-1) */
		if (!(en & 4))
			return false;
		v[0] = 0x00100000 | h;
		v[1] = w - 1;
		return true;
	case 0x2980:			/* PMRG_R3: (h/2, w-1) */
		if (!(en & 8))
			return false;
		v[0] = 0x00100000 | (h / 2);
		v[1] = w - 1;
		return true;
	case 0x3000:			/* CRP_R9 */
		if (!(en & 16))
			return false;
		v[0] = w2 << 16;
		v[1] = (h - 1) << 16;
		return true;
	case 0x3040:			/* CRP_R10 */
		if (!(en & 32))
			return false;
		v[0] = w2 << 16;
		v[1] = (h - 1) << 16;
		return true;
	}
	return false;
}
/* 1 = also replay the raw page-3 vendor MAIN blocks that our curated
 * rubens_kcq_tbl omitted (0x2500/0x2520/0x2550/0x2570 window config, 0x2840 AA
 * table, 0x45d0 coefficient DMA base). Off by default until validated. */
static int p_raw_extra;
module_param(p_raw_extra, int, 0644);
/* 1 = recompute the vendor 0x2570 AA/LTM window block ("rubens_raw_extra_tbl")
 * from the streaming geometry.  Vendor literals are the MIUI photo window
 * (4640x3472 -> 0x2578=0x090F0000/0x257C=0x06C70000); for a 4000x3000 stream
 * they must be 0x07CF0000/0x05DB0000 (w/2-1, h/2-1). */
static int p_win_mode = 1;
module_param(p_win_mode, int, 0644);
MODULE_PARM_DESC(p_win_mode,
		 "1 = rebuild the 0x2570 AA/LTM window for stream geometry");
/* 1 = also replay the raw page-3 0x45d0 coefficient DMA base pair. Split from
 * p_raw_extra because it drives a large coefficient fetch (2047x15x4B) that
 * hung the box when pointed at a 64 KB scratch. */
static int p_raw_extra_dma;
module_param(p_raw_extra_dma, int, 0644);
/* 1 = replay the four vendor raw "servant" coefficient images
 * (page-3 0x6000/0x67fc/0x6ff8/0x77f4) captured from the MIUI photo run. */
static int p_raw_servant;
module_param(p_raw_servant, int, 0644);
/* 1 = override the curated raw page-3 values with the photo/image-scenario
 * values captured from MIUI camera (non-DMA blocks only; the DMA inputs are
 * still driven by our own stats/IMGO sections). */
static int p_raw_full;
module_param(p_raw_full, int, 0644);
/* 1 = replay the exact vendor page-3 MAIN CQ table (82 blocks) parsed from
 * the HyperOS preview dump. 0x4980 (vendor CQ-buffer IOVA) and 0x4994
 * (hardware frame seq) are substituted with ours, never copied.
 */
/* K50 fps (12-07): the RAW pipe's interrupt-enable register was never
 * programmed, so REG_CTL_RAW_INT_EN stayed 0x0 and the SOF interrupt stayed
 * masked.  The SOF handler then only ran at the pipeline trickle rate
 * (~3-5/s) instead of the sensor's 30 fps.  Enable the CAM interrupt set
 * (which includes SOF_INT_ST) once per raw device. */
static int p_raw_int_en = 1;
module_param(p_raw_int_en, int, 0644);
MODULE_PARM_DESC(p_raw_int_en,
	"K50 fps: 1=program REG_CTL_RAW_INT_EN with INT_ST_MASK_CAM (unmasks SOF)");

static bool rubens_raw_int_en_done;

void rubens_raw_int_en_enable(struct mtk_raw_device *dev)
{
	if (!p_raw_int_en || rubens_raw_int_en_done)
		return;
	/* Only SOF: enabling the whole CAM set (HW/SW_PASS1_DON etc.) disrupted
	 * the pipeline with unwritten-buffer errors, so unmask SOF alone. */
	writel_relaxed(SOF_INT_ST,
		       dev->base + REG_CTL_RAW_INT_EN);
	rubens_raw_int_en_done = true;
	dev_info(dev->dev, "RUBENS-RAWINTEN INT_EN=0x%x (SOF unmasked)\n",
		 (u32)readl_relaxed(dev->base + REG_CTL_RAW_INT_EN));
}

/* K50 color (12-07): emit the vendor's 3x3 color-correction matrices.
 * The vendor CQ carries them at 0x51000 / 0x52000 (9 words each, identical
 * values).  Without them the frame comes out strongly red-shifted (R >> G,B)
 * even though the per-channel digital gains are balanced. */
static int p_ccm = 0;
module_param(p_ccm, int, 0644);
MODULE_PARM_DESC(p_ccm,
	"K50 color: emit the vendor 3x3 CCM matrices at 0x51000/0x52000");

static int p_vendor_cq;
module_param(p_vendor_cq, int, 0644);
MODULE_PARM_DESC(p_vendor_cq, "K50: replay exact vendor MAIN CQ table");
static int p_cq_dump;
module_param(p_cq_dump, int, 0644);
MODULE_PARM_DESC(p_cq_dump, "K50: print every composed MAIN CQ descriptor (off/cnt)");
/* CRP_R3 (0x0c00) crop window that feeds IMGO. The vendor photo CQ carries
 * the MIUI capture geometry (word0 = 0x00100000|h with h=3472, word1 =
 * (w-1)<<16 with w=4640), so a 1920x1080 stream is cropped by a window sized
 * for the full 4640x3472 photo frame.  0 = replay the vendor literals,
 * 1 = recompute words 0/1 from the streaming format, 2 = omit the block. */
static int p_crp_mode = 1;
module_param(p_crp_mode, int, 0644);
/* PMRG (page-3 0x2940/0x2980) block that the vendor CQ always carries before
 * CRP (libccd config_imgo_branch: PMRG chunk -> CTL_EN |= 0x4000 -> CRP ops ->
 * MOD5 IMGO).  Our curated table never wrote it, so the pixel path between TG
 * and IMGO is unconfigured.  0 = off, 1 = write PMRG + set CTL_EN bit14
 * (vendor-faithful), 2 = write PMRG registers only. */
static int p_pmrg_mode;
module_param(p_pmrg_mode, int, 0644);
/* CTL_MISC (0x060) as programmed by the CQ.  Vendor/MIUI value is 0x80014,
 * i.e. CTL_DB_EN(BIT4)=1 with CTL_DB_LOAD_FORCE(BIT5)=0: the shadow set is
 * only latched on a vsync event.  Since this port has never seen a CAM vsync
 * (REG_CTL_RAW_INT_STAT 0x104 stays 0), that is a deadlock - nothing loads,
 * so nothing can vsync.  0 = keep the vendor value; otherwise use this value
 * verbatim (e.g. 0x80034 to force one shadow load per CQ pass). */
static int p_misc;
module_param(p_misc, int, 0644);
/* 1 = replay the vendor stream_on() double-buffer arm sequence inside
 * apply_cq(): enable_tg_db(0) -> enable_tg_db(1) -> toggle_db().  Vendor calls
 * those at every start_streaming (mtk_cam-raw.c:1881-1940, steps 4/5) right
 * before setting TG_VFDATA_EN, but this port never reaches stream_on() (it is
 * gated behind a CQ-done that only happens once the pipeline already runs), so
 * the TG shadow set is never re-armed at stream start.  With CTL_DB_EN only
 * (vendor MISC 0x80014) the shadow page is latched on a vsync event; if the
 * arm edge is missing nothing ever latches.  0 = off (default). */
static int p_tgdb;
module_param(p_tgdb, int, 0644);
static int p_tgdb_rearm;
module_param(p_tgdb_rearm, int, 0644);
MODULE_PARM_DESC(p_tgdb_rearm, "1 = re-arm the TG shadow page (enable_tg_db/toggle_db) in the irq thread right after each per-frame CQ trigger, i.e. the vendor stream_on() order");
/* K50 H5: 1 = pin the shadow (inner) TG_SEN_MODE/VF_CON to good values
 * between enable_tg_db(0) and the arm edge, so the vsync load can only
 * latch live config (0 = off, A/B). */
static int p_tg_pin = 1;
module_param(p_tg_pin, int, 0644);
/* 1 = ALSO write the IMGO pixel-path block straight into the inner (working)
 * register page, the way RUBENS-TGFORCE2 already does for TG_SEN_MODE/VF_CON.
 * Measured on MT6895: after the CQ runs, the inner page latches CTL_EN/MOD5/
 * MOD6/MISC but keeps IMGO base/size at 0 and CRP at its reset default
 * (0x0001ffff/0xffff0000) -- the ORIDMA therefore has no destination and its
 * SMI counters stay dead.  Default 0 = CQ (outer page) only. */
/* 0 (default, vendor-faithful) = append only 8 IMGO words (0x4880..0x489c):
 * the vendor composed CQ never touches IMGO CON0/CON1 (0x48a0/0x48a4), and
 * the hardware reset default of CON0 is 0x10000a00 -- writing 0 there
 * (our previous 10-word block) can kill the ORIDMA.  1 = old 10-word
 * behaviour that also writes CON0/CON1 (p_imgo_con0/p_imgo_con1). */
static int p_imgo_tail;
module_param(p_imgo_tail, int, 0644);
/* K50 2026-11-27: the vendor per-frame CQ writes the IMGO base descriptor as
 * **4 words** (0x4880..0x488c) and keeps 0x4890..0x489c in a separate 4-word
 * descriptor; our 8-word IMGO block therefore writes 0x4890/0x4894/0x4898/
 * 0x489c a second time every frame (plus the curated 0x0890 block writes them
 * once more).  1 = append only the vendor's 4 words.
 */
static int p_imgo_split;
module_param(p_imgo_split, int, 0644);
MODULE_PARM_DESC(p_imgo_split,
	"K50: 1 = only 4 IMGO words like the vendor CQ (0x4880..0x488c)");
static int p_misc_vendor;
module_param(p_misc_vendor, int, 0644);
static int p_imgo_inner;
module_param(p_imgo_inner, int, 0644);
/* 1 = also dump the seninf CAM_MUX (PCSR/GCSR) window and the CAM interrupt
 * status registers while streaming.  Read-only: proves whether the seninf side
 * is routed to this CAM and whether pixel clocks ever reach it. */
static int p_cammux_dump = 1;
module_param(p_cammux_dump, int, 0644);
static void __iomem *rubens_seninf_if;
static void *rubens_yuv_va;
static dma_addr_t rubens_yuv_dma;
/* Scratch for the raw page-3 0x45d0 coefficient DMA base pair. */
static void *rubens_raw_extra_va;
static dma_addr_t rubens_raw_extra_dma;

/* YUV-page ORIDMAO output base offsets (REG_YUVO_R1_BASE .. TNCSYO_R1_BASE). */
static const u32 rubens_yuv_out[] = {
	0x4200, 0x42b0, 0x4360, 0x4410,	/* YUVO/BO/CO/DO_R1 */
	0x44c0, 0x4570, 0x4620, 0x46d0,	/* YUVO/BO/CO/DO_R3 */
	0x4780, 0x47c0, 0x4800, 0x4840,	/* YUVO/BO_R2, YUVO/BO_R4 */
	0x4c00, 0x4c40,			/* YUVO/BO_R5 */
	0x4880, 0x48c0, 0x4900, 0x4940, 0x4980, /* RZH1N2TO/BO R1/R2/R3 */
	0x49c0, 0x4a00, 0x4a40,		/* DRZS4NO R1/R2/R3 */
	0x4ac0,				/* ACTSO_R1 */
	0x4bc0,				/* TNCSYO_R1 */
};

/* Fill the 10-value IMGO ORIDMA block (see layout above). */
static void rubens_fill_imgo_regs(u32 *im, u32 w, u32 h, u32 fourcc,
				dma_addr_t daddr)
{
	u32 bpp = p_imgo_bpp;
	u32 bus, bytes, stride;

	if (!bpp)
		bpp = mtk_cam_get_pixel_bits(mtk_cam_get_img_fmt(fourcc));
	if (!bpp)
		bpp = 10;

	memset(im, 0, 10 * sizeof(u32));
	bus = (ALIGN(bpp, 16) << p_imgo_pxl) >> 3;
	if (!bus)
		bus = 4;
	bytes = DIV_ROUND_UP(w * bpp, 8);
	stride = p_imgo_stride ? (u32)p_imgo_stride : ALIGN(bytes, bus);

	im[0] = (u32)daddr;
	im[1] = (u32)(daddr >> 32);
	/* XSIZE is bytes-per-line - 1 (vendor value), independent of STRIDE. */
	im[4] = p_imgo_xsize ? (u32)p_imgo_xsize : (bytes - 1);
	im[5] = h - 1;		/* YSIZE */
	im[6] = stride;		/* STRIDE */
	im[7] = (u32)p_imgo_conv;
	im[8] = (u32)p_imgo_con0;
	im[9] = (u32)p_imgo_con1;
}


/* K50 (12-16): issue a CQ whose only per-frame content is the IMGO block,
 * pointing at a buffer we already know about.  This is the escape hatch from
 * the starvation loop: frame_start currently finds composed_buffer_list empty
 * on every single frame (measured: sofmiss_nosd == sof), so nothing is ever
 * applied, the hardware replays one stale CQ, and only one buffer is written.
 * The addresses are known before streaming starts (v4l2cap queues all eight
 * buffers first, and rubens_qring reports qr=8), so this path needs no s_data.
 */
extern struct mtk_cam_working_buf_entry *
mtk_cam_working_buf_get(struct mtk_cam_ctx *ctx);
extern void apply_cq(struct mtk_raw_device *dev, int initial, dma_addr_t cq_addr,
		     unsigned int cq_size, unsigned int cq_offset,
		     unsigned int sub_cq_size, unsigned int sub_cq_offset);

int rubens_apply_imgo_only(struct mtk_cam_ctx *ctx, struct mtk_raw_device *dev,
			   dma_addr_t daddr, u32 w, u32 h, u32 fourcc)
{
	struct mtk_cam_working_buf_entry *e;
	struct mtk_cq_builder b;
	struct resource *res;
	u32 raw_base, im[10];
	int size;

	res = platform_get_resource(to_platform_device(dev->dev),
				    IORESOURCE_MEM, 0);
	if (!res)
		return -1;
	raw_base = (u32)res->start;

	e = mtk_cam_working_buf_get(ctx);
	if (!e)
		return -1;

	b.desc = (struct mtk_cq_desc *)e->buffer.va;
	b.desc_start = b.desc;
	b.is_sub = 0;
	b.values_end = (u32 *)((u8 *)e->buffer.va + e->buffer.size);
	b.values = b.values_end;
	b.desc_iova = e->buffer.iova;
	b.values_end_iova = e->buffer.iova + e->buffer.size;

	/* minimal CAMCTL head, same values the vendor table opens with */
	{
		u32 head[5] = { 0x15, 0x1, 0x0, 0x0, 0x7ff };
		u32 mod6 = 0x08;

		if (!mtk_cq_append(&b, raw_base + 0x000, head, 5))
			return -1;
		if (!mtk_cq_append(&b, raw_base + 0x014, &mod6, 1))
			return -1;
	}

	rubens_fill_imgo_regs(im, w, h, fourcc, daddr);
	if (!mtk_cq_append(&b, raw_base + 0x4880, im, 10))
		return -1;

	mtk_cq_desc_end(&b);

	size = (int)((u8 *)b.desc - (u8 *)e->buffer.va);
	apply_cq(dev, 0, e->buffer.iova, size, 0, size, 0);

	return size;
}

static dma_addr_t rubens_imgo_iova, rubens_aao_iova;
unsigned int rubens_w, rubens_h;
static void *rubens_aao_va;	/* meta (AAO stats) buffer VA */
static unsigned int rubens_aao_size;

static int debug_dump_fbc;
module_param(debug_dump_fbc, int, 0644);
MODULE_PARM_DESC(debug_dump_fbc, "debug: dump fbc");

#define MTK_RAW_STOP_HW_TIMEOUT			(33)

#define MTK_CAMSYS_RES_IDXMASK		0xF0
#define MTK_CAMSYS_RES_BIN_TAG		0x10
#define MTK_CAMSYS_RES_FRZ_TAG		0x20
#define MTK_CAMSYS_RES_HWN_TAG		0x30
#define MTK_CAMSYS_RES_CLK_TAG		0x40

#define MTK_CAMSYS_RES_PLAN_NUM		10
#define TGO_MAX_PXLMODE		8
#define FRZ_PXLMODE_THRES		71
#define MHz		1000000
#define MTK_CAMSYS_PROC_DEFAULT_PIXELMODE	2
#define DC_DEFAULT_CAMSV_PIXELMODE			8

#define MTK_RAW_H_LATENCY				36
#define MTK_RAW_W_OVERHEAD_SINGLE		3
#define MTK_RAW_W_OVERHEAD_2_RAW		5
#define MTK_RAW_W_OVERHEAD_3_RAW		10

#define DC_SUPPORT_RAW_FEATURE_MASK	\
	(STAGGER_2_EXPOSURE_LE_SE | STAGGER_2_EXPOSURE_SE_LE)

#define sizeof_u32(__struct__) ((sizeof(__struct__) + sizeof(u32) - 1)/ \
				sizeof(u32))

enum MTK_CAMSYS_RES_STEP {
	E_RES_BASIC,
	E_RES_BIN_S = MTK_CAMSYS_RES_BIN_TAG,
	E_RES_BIN0 = E_RES_BIN_S,
	E_RES_BIN1,
	E_RES_BIN_E,
	E_RES_FRZ_S = MTK_CAMSYS_RES_FRZ_TAG,
	E_RES_FRZ0 = E_RES_FRZ_S,
	E_RES_FRZ1,
	E_RES_FRZ_E,
	E_RES_HWN_S = MTK_CAMSYS_RES_HWN_TAG,
	E_RES_HWN0 = E_RES_HWN_S,
	E_RES_HWN1,
	E_RES_HWN2,
	E_RES_HWN_E,
	E_RES_CLK_S = MTK_CAMSYS_RES_CLK_TAG,
	E_RES_CLK0 = E_RES_CLK_S,
	E_RES_CLK1,
	E_RES_CLK2,
	E_RES_CLK3,
	E_RES_CLK_E,
};

enum MTK_CAMSYS_MAXLB_CHECK_RESULT {
	LB_CHECK_OK = 0,
	LB_CHECK_CBN,
	LB_CHECK_QBN,
	LB_CHECK_BIN,
	LB_CHECK_FRZ,
	LB_CHECK_TWIN,
	LB_CHECK_RAW,
};


#define CAM_RAW_PROCESS_MAX_LINE_BUFFER		(6632)
#define CAM_RAW_FRZ_MAX_LINE_BUFFER		(6632)
#define CAM_RAW_BIN_MAX_LINE_BUFFER		(12000)
#define CAM_RAW_QBND_MAX_LINE_BUFFER		(16000)
#define CAM_RAW_CBN_MAX_LINE_BUFFER		(18472)
#define CAM_TWIN_PROCESS_MAX_LINE_BUFFER	(12400)

struct cam_resource_plan {
	int cam_resource[MTK_CAMSYS_RES_STEP_NUM];
};

enum resource_strategy_id {
	RESOURCE_STRATEGY_QPR = 0,
	RESOURCE_STRATEGY_PQR,
	RESOURCE_STRATEGY_RPQ,
	RESOURCE_STRATEGY_QRP,
	RESOURCE_STRATEGY_NUMBER
};

static const struct cam_resource_plan raw_resource_strategy_plan[] = {
	[RESOURCE_STRATEGY_QPR] = {
		.cam_resource = {
			E_RES_BASIC, E_RES_HWN1, E_RES_CLK1, E_RES_CLK2,
			E_RES_CLK3, E_RES_FRZ1, E_RES_BIN1, E_RES_HWN2} },
	[RESOURCE_STRATEGY_PQR] = {
		.cam_resource = {
			E_RES_BASIC, E_RES_HWN1, E_RES_HWN2, E_RES_FRZ1,
			E_RES_BIN1, E_RES_CLK1, E_RES_CLK2, E_RES_CLK3} },
	[RESOURCE_STRATEGY_RPQ] = {
		.cam_resource = {
			E_RES_BASIC, E_RES_FRZ1, E_RES_BIN1, E_RES_CLK1,
			E_RES_CLK2, E_RES_CLK3, E_RES_HWN1, E_RES_HWN2} },
	[RESOURCE_STRATEGY_QRP] = {
		.cam_resource = {
			E_RES_BASIC, E_RES_CLK1, E_RES_CLK2, E_RES_CLK3,
			E_RES_HWN1, E_RES_HWN2, E_RES_FRZ1, E_RES_BIN1} },
};

/* stagger raw select and mode decision preference */
#define STAGGER_MAX_STREAM_NUM 4

struct cam_stagger_select {
	int raw_select;
	int mode_decision;
};

struct cam_stagger_order {
	struct cam_stagger_select stagger_select[STAGGER_MAX_STREAM_NUM];
};

enum cam_stagger_stream_mode_plan {
	STAGGER_STREAM_PLAN_OTF_ALL = 0,
	STAGGER_STREAM_PLAN_OFF_ALL,
	STAGGER_STREAM_PLAN_OTF_DCIF_OFF_2EXP,
	STAGGER_STREAM_PLAN_OTF_DCIF_OFF_3EXP,
	STAGGER_STREAM_PLAN_NUM_MAX
};

enum cam_stagger_raw_select {
	RAW_SELECTION_A = 1 << MTKCAM_PIPE_RAW_A,
	RAW_SELECTION_B = 1 << MTKCAM_PIPE_RAW_B,
	RAW_SELECTION_C = 1 << MTKCAM_PIPE_RAW_C,
	RAW_SELECTION_AB_AUTO =
	(1 << MTKCAM_PIPE_RAW_A | 1 << MTKCAM_PIPE_RAW_B),
	RAW_SELECTION_AUTO =
	(1 << MTKCAM_PIPE_RAW_A | 1 << MTKCAM_PIPE_RAW_B | 1 << MTKCAM_PIPE_RAW_C),
};

static const struct cam_stagger_order stagger_mode_plan[] = {
	[STAGGER_STREAM_PLAN_OTF_ALL] = {
		.stagger_select = {
			{.raw_select = RAW_SELECTION_AUTO, .mode_decision = HW_MODE_ON_THE_FLY},
			{.raw_select = RAW_SELECTION_AUTO, .mode_decision = HW_MODE_ON_THE_FLY},
			{.raw_select = RAW_SELECTION_AUTO, .mode_decision = HW_MODE_ON_THE_FLY},
			{.raw_select = RAW_SELECTION_AUTO, .mode_decision = HW_MODE_ON_THE_FLY}
			} },
	[STAGGER_STREAM_PLAN_OFF_ALL] = {
		.stagger_select = {
			{.raw_select = RAW_SELECTION_C, .mode_decision = HW_MODE_OFFLINE},
			{.raw_select = RAW_SELECTION_C, .mode_decision = HW_MODE_OFFLINE},
			{.raw_select = RAW_SELECTION_C, .mode_decision = HW_MODE_OFFLINE},
			{.raw_select = RAW_SELECTION_C, .mode_decision = HW_MODE_OFFLINE}
			} },
	[STAGGER_STREAM_PLAN_OTF_DCIF_OFF_2EXP] = {
		.stagger_select = {
			{.raw_select = RAW_SELECTION_AUTO, .mode_decision = HW_MODE_ON_THE_FLY},
			{.raw_select = RAW_SELECTION_AUTO, .mode_decision = HW_MODE_DIRECT_COUPLED},
			{.raw_select = RAW_SELECTION_AUTO, .mode_decision = HW_MODE_OFFLINE},
			{.raw_select = RAW_SELECTION_AUTO, .mode_decision = HW_MODE_OFFLINE}
			} },
	[STAGGER_STREAM_PLAN_OTF_DCIF_OFF_3EXP] = {
		.stagger_select = {
			{.raw_select = RAW_SELECTION_AB_AUTO, .mode_decision = HW_MODE_ON_THE_FLY},
			{.raw_select = RAW_SELECTION_C, .mode_decision = HW_MODE_DIRECT_COUPLED},
			{.raw_select = RAW_SELECTION_AUTO, .mode_decision = HW_MODE_OFFLINE},
			{.raw_select = RAW_SELECTION_AUTO, .mode_decision = HW_MODE_OFFLINE}
			} },
};

static const struct v4l2_mbus_framefmt mfmt_default = {
	.code = MEDIA_BUS_FMT_SBGGR10_1X10,
	.width = DEFAULT_WIDTH,
	.height = DEFAULT_HEIGHT,
	.field = V4L2_FIELD_NONE,
	.colorspace = V4L2_COLORSPACE_SRGB,
	.xfer_func = V4L2_XFER_FUNC_DEFAULT,
	.ycbcr_enc = V4L2_YCBCR_ENC_DEFAULT,
	.quantization = V4L2_QUANTIZATION_DEFAULT,
};

static int mtk_raw_pde_get_ctrl(struct v4l2_ctrl *ctrl)
{
	struct mtk_raw_pipeline *pipeline;
	struct mtk_cam_pde_info *pde_info_user;
	struct device *dev;
	int i;

	pipeline = mtk_cam_ctrl_handler_to_raw_pipeline(ctrl->handler);
	dev = pipeline->raw->devs[pipeline->id];

	for (i = CAM_SET_CTRL; i < CAM_CTRL_NUM; i++) {
		pde_info_user =
			(struct mtk_cam_pde_info *)ctrl->p_new.p + i;
		pde_info_user->pdo_max_size =
			pipeline->pde_config.pde_info[i].pdo_max_size;
		pde_info_user->pdi_max_size =
			pipeline->pde_config.pde_info[i].pdi_max_size;
		pde_info_user->pd_table_offset =
			pipeline->pde_config.pde_info[i].pd_table_offset;
		pde_info_user->meta_cfg_size =
			pipeline->pde_config.pde_info[i].meta_cfg_size;
		pde_info_user->meta_0_size =
			pipeline->pde_config.pde_info[i].meta_0_size;
		dev_dbg(dev,
			"%s:type[%s] pdo/pdi/offset/cfg_sz/0_sz:%d/%d/%d/%d/%d\n",
			__func__, i == CAM_SET_CTRL ? "SET" : "TRY",
			pde_info_user->pdo_max_size,
			pde_info_user->pdi_max_size,
			pde_info_user->pd_table_offset,
			pde_info_user->meta_cfg_size,
			pde_info_user->meta_0_size);
	}
	return 0;
}

static inline int mtk_pixelmode_val(int pxl_mode)
{
	int val = 0;

	switch (pxl_mode) {
	case 1:
		val = 0;
		break;
	case 2:
		val = 1;
		break;
	case 4:
		val = 2;
		break;
	case 8:
		val = 3;
		break;
	default:
		break;
	}

	return val;
}

static int mtk_raw_get_ctrl(struct v4l2_ctrl *ctrl)
{
	struct mtk_cam_resource *user_res;
	struct mtk_raw_pipeline *pipeline;
	struct device *dev;
	int ret = 0;

	pipeline = mtk_cam_ctrl_handler_to_raw_pipeline(ctrl->handler);
	dev = pipeline->raw->devs[pipeline->id];

	if (ctrl->id == V4L2_CID_MTK_CAM_RAW_RESOURCE_CALC) {
		user_res = (struct mtk_cam_resource *)ctrl->p_new.p;
		user_res->sensor_res = pipeline->user_res.sensor_res;
		user_res->raw_res = pipeline->user_res.raw_res;
		if (user_res->sink_fmt)
			ret = mtk_cam_res_copy_fmt_to_user(pipeline,
							   user_res,
							   pipeline->user_res.sink_fmt);
	} else if (ctrl->id == V4L2_CID_MTK_CAM_RAW_RESOURCE_UPDATE) {
		ctrl->val = pipeline->sensor_mode_update;
		dev_info(dev,
			 "%s:pipe(%d): V4L2_CID_MTK_CAM_RAW_RESOURCE_UPDATE: %d\n",
			 __func__, pipeline->id, pipeline->sensor_mode_update);
	} else if (ctrl->id >= V4L2_CID_MTK_CAM_USED_ENGINE_TRY &&
		   ctrl->id <= V4L2_CID_MTK_CAM_FRZ_TRY) {
		/**
		 * Read the determined resource for the "try" format
		 * negotiation result
		 */
		mutex_lock(&pipeline->try_res_config.resource_lock);
		switch (ctrl->id) {
		case V4L2_CID_MTK_CAM_USED_ENGINE_TRY:
			ctrl->val = pipeline->try_res_config.raw_num_used;
			break;
		case V4L2_CID_MTK_CAM_BIN_TRY:
			ctrl->val = pipeline->try_res_config.bin_enable;
			break;
		case V4L2_CID_MTK_CAM_FRZ_TRY:
			ctrl->val = pipeline->try_res_config.frz_enable ?
				    pipeline->try_res_config.frz_ratio : 100;
			break;
		default:
			dev_info(dev,
				 "%s:pipe(%d): unknown resource CID: %d\n",
				 __func__, pipeline->id, ctrl->id);
			break;
		}
		mutex_unlock(&pipeline->try_res_config.resource_lock);
	} else if (ctrl->id == V4L2_CID_MTK_CAM_PDE_INFO) {
		mtk_raw_pde_get_ctrl(ctrl);
	} else if (ctrl->id == V4L2_CID_MTK_CAM_SYNC_ID) {
		mutex_lock(&pipeline->res_config.resource_lock);
		*ctrl->p_new.p_s64 = pipeline->sync_id;
		mutex_unlock(&pipeline->res_config.resource_lock);
	} else {
		/**
		 * Read the determined resource for the "set" format
		 * negotiations result
		 */
		mutex_lock(&pipeline->res_config.resource_lock);
		switch (ctrl->id) {
		case V4L2_CID_MTK_CAM_USED_ENGINE:
			ctrl->val = pipeline->res_config.raw_num_used;
			break;
		case V4L2_CID_MTK_CAM_BIN_LIMIT:
			ctrl->val = pipeline->res_config.bin_limit;
			break;
		case V4L2_CID_MTK_CAM_BIN:
			ctrl->val = pipeline->res_config.bin_enable;
			break;
		case V4L2_CID_MTK_CAM_FRZ:
			ctrl->val = pipeline->res_config.frz_enable ?
				    pipeline->res_config.frz_ratio : 100;
			break;
		default:
			dev_info(dev,
				 "%s:pipe(%d): unknown try resource CID: %d\n",
				 __func__, pipeline->id, ctrl->id);
			break;
		}
		mutex_unlock(&pipeline->res_config.resource_lock);

	}

	dev_dbg(dev, "%s:pipe(%d):id(%s) val(%d)\n",
		__func__, pipeline->id, ctrl->name, ctrl->val);
	return ret;
}

int
mtk_cam_res_copy_fmt_from_user(struct mtk_raw_pipeline *pipeline,
			       struct mtk_cam_resource *res_user,
			       struct v4l2_mbus_framefmt *dest)
{
	long bytes;
	struct device *dev = pipeline->raw->devs[pipeline->id];

	if (!res_user->sink_fmt) {
		dev_info(dev,
			 "%s:pipe(%d): sink_fmt can't be NULL for res ctrl\n",
			 __func__, pipeline->id);

		return -EINVAL;
	}

	bytes = copy_from_user(dest, (void *)res_user->sink_fmt,
			       sizeof(*dest));
	if (bytes) {
		dev_info(dev,
			 "%s:pipe(%d): copy_from_user on sink_fmt failed (%ld)\n",
			 __func__, pipeline->id, bytes);
		return -EINVAL;
	}

	return 0;
}

int
mtk_cam_res_copy_fmt_to_user(struct mtk_raw_pipeline *pipeline,
			     struct mtk_cam_resource *res_user,
			     struct v4l2_mbus_framefmt *src)
{
	long bytes;
	struct device *dev = pipeline->raw->devs[pipeline->id];

	/* return the fmt to the users */
	bytes = copy_to_user((void *)res_user->sink_fmt, src, sizeof(*src));
	if (bytes) {
		dev_info(dev,
			 "%s:pipe(%d): copy_to_user on sink_fmt failed (%ld)\n",
			 __func__, pipeline->id, bytes);

		return -EINVAL;
	}

	return 0;
}

int mtk_cam_raw_res_store(struct mtk_raw_pipeline *pipeline,
			  struct mtk_cam_resource *res_user)
{
	struct device *dev = pipeline->raw->devs[pipeline->id];

	dev_info(dev,
		 "%s:pipe(%d): from user: sensor:%d/%d/%lld/%lld/%d/%d, raw:%d/%d/%d/%d/%d/%d/%d/%d/%lld\n",
		 __func__, pipeline->id,
		 res_user->sensor_res.hblank, res_user->sensor_res.vblank,
		 res_user->sensor_res.pixel_rate,
		 res_user->sensor_res.cust_pixel_rate,
		 res_user->sensor_res.interval.denominator,
		 res_user->sensor_res.interval.numerator,
		 res_user->raw_res.feature, res_user->raw_res.bin,
		 res_user->raw_res.path_sel, res_user->raw_res.raw_max,
		 res_user->raw_res.raw_min, res_user->raw_res.raw_used,
		 res_user->raw_res.strategy, res_user->raw_res.pixel_mode,
		 res_user->raw_res.throughput);

	/* check user value of sensor input parameters */
	if (!mtk_cam_feature_is_pure_m2m(res_user->raw_res.feature) &&
		 (!res_user->sensor_res.pixel_rate || !res_user->sensor_res.hblank ||
	    !res_user->sensor_res.vblank ||
	    !res_user->sensor_res.interval.denominator ||
	    !res_user->sensor_res.interval.numerator)) {
		dev_info(dev,
			 "%s:pipe(%d): sensor info MUST be provided (TEST_PATTERN case)\n",
			 __func__, pipeline->id);
		/*test pattern case resource default copy*/
		pipeline->res_config.raw_num_used = 1;
		pipeline->res_config.bin_enable = 0;
		pipeline->res_config.tgo_pxl_mode = 1;
		pipeline->res_config.tgo_pxl_mode_before_raw = 1;
		pipeline->res_config.raw_path = 0;
		pipeline->res_config.hwn_limit_min = 1;
		pipeline->res_config.raw_feature = res_user->raw_res.feature;
		pipeline->feature_pending = res_user->raw_res.feature;
		pipeline->feature_active = res_user->raw_res.feature;
		pipeline->hw_mode = res_user->raw_res.hw_mode;
		pipeline->hw_mode_pending = res_user->raw_res.hw_mode;
		return 0;
	}

	/* check user value of raw input parameters */
	if (res_user->raw_res.feature == 0xFFFFFFFF)
		res_user->raw_res.feature = 0;

	if (res_user->raw_res.bin == 0xFF)
		res_user->raw_res.bin = 0;

	if (res_user->raw_res.strategy == 0xFFFF)
		res_user->raw_res.strategy = RESOURCE_STRATEGY_QRP;

	if (res_user->raw_res.raw_max == 0xFF)
		res_user->raw_res.raw_max = 2;

	if (res_user->raw_res.raw_min == 0xFF)
		res_user->raw_res.raw_min = 1;

	if (res_user->raw_res.raw_min > 1)
		res_user->raw_res.strategy = RESOURCE_STRATEGY_QPR;

	if (res_user->raw_res.path_sel == 0xFF)
		res_user->raw_res.path_sel = 0;

	dev_info(dev,
		 "%s:pipe(%d): driver adjusted: raw:%d/%d/%d/%d/%d/%d/%d/%d/%lld\n",
		 __func__, pipeline->id,
		 res_user->raw_res.feature, res_user->raw_res.bin,
		 res_user->raw_res.path_sel, res_user->raw_res.raw_max,
		 res_user->raw_res.raw_min, res_user->raw_res.raw_used,
		 res_user->raw_res.strategy, res_user->raw_res.pixel_mode,
		 res_user->raw_res.throughput);

	return 0;
}

static s64 mtk_cam_calc_pure_m2m_pixelrate(s64 width, s64 height,
					struct v4l2_fract *interval)
{
/* process + r/wdma margin = (1 + 5%) x (1 + 10%) */
#define PURE_M2M_PROCESS_MARGIN_N 11550
#define PURE_M2M_PROCESS_MARGIN_D 10000
	s64 prate = 0;
	int fps_n = interval->numerator;
	int fps_d = interval->denominator;

	prate = width * height * fps_d * PURE_M2M_PROCESS_MARGIN_N;
	do_div(prate, fps_n * PURE_M2M_PROCESS_MARGIN_D);

	pr_info("%s:width:%d height:%d interval:%d/%d prate:%lld\n",
		__func__, width, height, fps_n, fps_d, prate);
	return prate;
}

int
mtk_cam_raw_try_res_ctrl(struct mtk_raw_pipeline *pipeline,
			 struct mtk_cam_resource *res_user,
			 struct mtk_cam_resource_config *res_cfg,
			 struct v4l2_mbus_framefmt *sink_fmt)
{
	s64 prate = 0;
	int width, height, fps;
	struct device *dev = pipeline->raw->devs[pipeline->id];

	res_cfg->bin_limit = res_user->raw_res.bin; /* 1: force bin on */
	res_cfg->frz_limit = 0;
	res_cfg->hwn_limit_max = res_user->raw_res.raw_max;
	res_cfg->hwn_limit_min = res_user->raw_res.raw_min;
	res_cfg->hblank = res_user->sensor_res.hblank;
	res_cfg->vblank = res_user->sensor_res.vblank;
	res_cfg->sensor_pixel_rate = res_user->sensor_res.pixel_rate;
	res_cfg->res_plan = res_user->raw_res.strategy;
	res_cfg->raw_feature = res_user->raw_res.feature;
	res_cfg->raw_path = res_user->raw_res.path_sel;
	res_cfg->hw_mode = res_user->raw_res.hw_mode;

	// currently only support normal & stagger 2-exp
	if (res_cfg->hw_mode != 0) {
		if (res_cfg->raw_feature & ~DC_SUPPORT_RAW_FEATURE_MASK) {
			dev_info(dev, "feature(%d) not support hw_mode(%d)",
				res_cfg->raw_feature, res_cfg->hw_mode);
			res_cfg->hw_mode = HW_MODE_DEFAULT;
			res_user->raw_res.hw_mode = HW_MODE_DEFAULT;
		}
	}

	if (res_user->sensor_res.cust_pixel_rate)
		prate = res_user->sensor_res.cust_pixel_rate;
	else if (mtk_cam_feature_is_pure_m2m(res_cfg->raw_feature))
		prate = mtk_cam_calc_pure_m2m_pixelrate(
			sink_fmt->width, sink_fmt->height, &res_cfg->interval);
	else
		prate = mtk_cam_seninf_calc_pixelrate
					(pipeline->raw->cam_dev, sink_fmt->width,
					 sink_fmt->height,
					 res_user->sensor_res.hblank,
					 res_user->sensor_res.vblank,
					 res_user->sensor_res.interval.denominator,
					 res_user->sensor_res.interval.numerator,
					 res_user->sensor_res.pixel_rate);

	fps = res_user->sensor_res.interval.denominator;
	do_div(fps, res_user->sensor_res.interval.numerator);

	/*worst case throughput prepare for stagger dynamic switch exposure num*/
	if (mtk_cam_feature_is_stagger(res_cfg->raw_feature)) {
		if (mtk_cam_feature_is_2_exposure(res_cfg->raw_feature)) {
			dev_info(dev,
			 "%s:pipe(%d): worst case stagger 2exp prate (0x%x):%lld->%lld\n",
			 __func__, pipeline->id, res_cfg->raw_feature,
			 prate, prate * 3);
			prate = 2 * prate;
		} else if (mtk_cam_feature_is_3_exposure(res_cfg->raw_feature)) {
			dev_info(dev,
			 "%s:pipe(%d): worst case stagger 3exp prate (0x%x):%lld->%lld\n",
			 __func__, pipeline->id, res_cfg->raw_feature,
			 prate, prate * 3);
			prate = 3 * prate;
		}
	}
	mtk_raw_resource_calc(dev_get_drvdata(pipeline->raw->cam_dev),
			      res_cfg, prate,
			      res_cfg->res_plan, fps,
			      sink_fmt->width, sink_fmt->height, &width, &height);

	if (res_user->raw_res.bin && !res_cfg->bin_enable) {
		dev_info(dev,
			 "%s:pipe(%d): res calc failed on fource bin: user(%d)/bin_enable(%d)\n",
			 __func__, pipeline->id,	res_user->raw_res.bin,
			 res_cfg->bin_enable);
		return -EINVAL;
	}

	if (res_cfg->raw_num_used > res_user->raw_res.raw_max ||
	    res_cfg->raw_num_used < res_user->raw_res.raw_min) {
		dev_info(dev,
			 "%s:pipe(%d): res calc failed on raw used: user(%d/%d)/raw_num_used(%d)\n",
			 __func__, pipeline->id, res_user->raw_res.raw_max,
			 res_user->raw_res.raw_min, res_cfg->raw_num_used);
	}

	res_user->raw_res.pixel_mode = res_cfg->tgo_pxl_mode;
	res_user->raw_res.raw_used = res_cfg->raw_num_used;
	if (res_cfg->bin_limit == BIN_AUTO)
		res_user->raw_res.bin = res_cfg->bin_enable;
	else
		res_user->raw_res.bin = res_cfg->bin_limit;
	res_user->sensor_res.driver_buffered_pixel_rate = prate;

	dev_info(dev,
		 "%s:pipe(%d): res calc result: raw_used(%d)/bin(%d)/pixelmode(%d)/strategy(%d)/buffered_prate(%lld)\n",
		 __func__, pipeline->id, res_user->raw_res.raw_used,
		 res_user->raw_res.bin, res_user->raw_res.pixel_mode,
		 res_user->raw_res.strategy, prate);

	/**
	 * Other output not reveal to user now:
	 * res_cfg->res_strategy[MTK_CAMSYS_RES_STEP_NUM];
	 * res_cfg->clk_target;
	 * res_cfg->frz_enable;
	 * res_cfg->frz_ratio;
	 * res_cfg->tgo_pxl_mode;
	 */
	if (width != sink_fmt->width || height != sink_fmt->height) {
		dev_info(dev,
			 "%s:pipe(%d): size adjust info: raw: sink(%d,%d) res:(%d,%d)\n",
			 __func__, pipeline->id, sink_fmt->width,
			 sink_fmt->height, width, height);
	}

	return 0;

}

static int mtk_cam_raw_set_res_ctrl(struct v4l2_ctrl *ctrl)
{
	struct mtk_raw_pipeline *pipeline;
	struct mtk_cam_resource *res_user;
	struct v4l2_mbus_framefmt sink_fmt;
	struct device *dev;
	int ret = 0;

	pipeline = mtk_cam_ctrl_handler_to_raw_pipeline(ctrl->handler);
	dev = pipeline->raw->devs[pipeline->id];
	res_user = (struct mtk_cam_resource *)ctrl->p_new.p;

	ret = mtk_cam_raw_res_store(pipeline, res_user);
	pipeline->user_res = *res_user;

	if (media_entity_is_streaming(&pipeline->subdev.entity)) {
		/* If the pipeline is streaming, pending the change */
		dev_dbg(dev, "%s:pipe(%d): pending res calc has not been supported except bin\n",
			__func__, pipeline->id);
		return ret;
	}

	dev_dbg(dev,
		"%s:pipe(%d):streaming(%d), feature_pending(0x%x), raw_res.feature(0x%x), feature_active(0x%x)\n",
		__func__, pipeline->id, media_entity_is_streaming(&pipeline->subdev.entity),
		pipeline->feature_pending, pipeline->user_res.raw_res.feature,
		pipeline->feature_active);

	ret = mtk_cam_res_copy_fmt_from_user(pipeline, res_user, &sink_fmt);
	if (ret)
		return ret;

	pipeline->res_config.sink_fmt = sink_fmt;
	ret = mtk_cam_raw_try_res_ctrl(pipeline, res_user,
				       &pipeline->res_config, &sink_fmt);

	if (ret)
		return -EINVAL;

	return ret;
}

static int mtk_raw_set_res_ctrl(struct device *dev, struct v4l2_ctrl *ctrl,
				struct mtk_cam_resource_config *res_cfg,
				int pipe_id)
{
	int ret = 0;
	struct mtk_raw_pipeline *pipeline;

	pipeline = mtk_cam_ctrl_handler_to_raw_pipeline(ctrl->handler);

	if (ctrl->type == V4L2_CTRL_TYPE_INTEGER64)
		dev_dbg(dev, "%s:pipe(%d):(name:%s, val:%ld)\n", __func__,
			pipe_id, ctrl->name, *ctrl->p_new.p_s64);
	else
		dev_dbg(dev, "%s:pipe(%d):(name:%s, val:%d)\n", __func__,
			pipe_id, ctrl->name, ctrl->val);

	mutex_lock(&res_cfg->resource_lock);
	switch (ctrl->id) {
	case V4L2_CID_MTK_CAM_USED_ENGINE_LIMIT:
		res_cfg->hwn_limit_max = ctrl->val;
		break;
	case V4L2_CID_MTK_CAM_BIN_LIMIT:
		res_cfg->bin_limit = ctrl->val;
		break;
	case V4L2_CID_MTK_CAM_FRZ_LIMIT:
		res_cfg->frz_limit = ctrl->val;
		break;
	case V4L2_CID_MTK_CAM_RESOURCE_PLAN_POLICY:
		res_cfg->res_plan = ctrl->val;
		break;
	case V4L2_CID_MTK_CAM_RAW_PATH_SELECT:
		res_cfg->raw_path = ctrl->val;
		break;
	case V4L2_CID_HBLANK:
		res_cfg->hblank = ctrl->val;
		break;
	case V4L2_CID_VBLANK:
		res_cfg->vblank = ctrl->val;
		break;
	case V4L2_CID_MTK_CAM_PIXEL_RATE:
		res_cfg->sensor_pixel_rate = *ctrl->p_new.p_s64;
		break;
	case V4L2_CID_MTK_CAM_SYNC_ID:
		pipeline->sync_id = *ctrl->p_new.p_s64;
		break;
	case V4L2_CID_MTK_CAM_MSTREAM_EXPOSURE:
		pipeline->mstream_exposure = *(struct mtk_cam_mstream_exposure *)ctrl->p_new.p;
		pipeline->mstream_exposure.valid = 1;
		break;
	case V4L2_CID_MTK_CAM_HSF_EN:
		res_cfg->enable_hsf_raw = ctrl->val;
		break;
	default:
		dev_info(dev,
			 "%s:pipe(%d):ctrl(id:0x%x,val:%d) not handled\n",
			 __func__, pipe_id, ctrl->id, ctrl->val);
		ret = -EINVAL;
		break;
	}
	mutex_unlock(&res_cfg->resource_lock);

	return ret;
}

static int mtk_raw_pde_try_set_ctrl(struct v4l2_ctrl *ctrl,
				    enum mtk_cam_ctrl_type ctrl_type)
{
	struct mtk_raw_pipeline *pipeline;
	struct mtk_cam_pde_info *pde_info_pipe;
	struct mtk_cam_pde_info *pde_info_user;
	struct device *dev;
	struct mtk_cam_video_device *node;
	struct mtk_cam_dev_node_desc *desc;
	const struct v4l2_format *default_fmt;
	bool is_reset;

	pipeline = mtk_cam_ctrl_handler_to_raw_pipeline(ctrl->handler);
	dev = pipeline->raw->devs[pipeline->id];

	pde_info_pipe = &pipeline->pde_config.pde_info[ctrl_type];
	pde_info_user =
		(struct mtk_cam_pde_info *)ctrl->p_new.p + ctrl_type;

	if (!pde_info_user->pdo_max_size || !pde_info_user->pdi_max_size)
		is_reset = true;
	else
		is_reset = false;

	pde_info_pipe->pdo_max_size = pde_info_user->pdo_max_size;
	pde_info_pipe->pdi_max_size = pde_info_user->pdi_max_size;

	/* meta config */
	node = &pipeline->vdev_nodes[MTK_RAW_META_IN - MTK_RAW_SINK_NUM];
	desc = &node->desc;
	default_fmt = &desc->fmts[desc->default_fmt_idx].vfmt;
	if (!is_reset) {
		pde_info_pipe->pd_table_offset = default_fmt->fmt.meta.buffersize;
		pde_info_pipe->meta_cfg_size = default_fmt->fmt.meta.buffersize +
						pde_info_pipe->pdi_max_size;
		if (ctrl_type == CAM_SET_CTRL)
			node->active_fmt.fmt.meta.buffersize =
				pde_info_pipe->meta_cfg_size;
	} else {
		if (ctrl_type == CAM_SET_CTRL)
			node->active_fmt.fmt.meta.buffersize =
				default_fmt->fmt.meta.buffersize;
	}

	/* meta 0 */
	node = &pipeline->vdev_nodes[MTK_RAW_META_OUT_0 - MTK_RAW_SINK_NUM];
	desc = &node->desc;
	default_fmt = &desc->fmts[desc->default_fmt_idx].vfmt;
	if (!is_reset) {
		pde_info_pipe->meta_0_size = default_fmt->fmt.meta.buffersize +
						pde_info_pipe->pdo_max_size;
		if (ctrl_type == CAM_SET_CTRL)
			node->active_fmt.fmt.meta.buffersize = pde_info_pipe->meta_0_size;
	} else {
		if (ctrl_type == CAM_SET_CTRL)
			node->active_fmt.fmt.meta.buffersize =
				default_fmt->fmt.meta.buffersize;
	}

	if (!is_reset) {
		dev_dbg(dev,
			"%s:type[%s] pdo/pdi/offset/cfg_sz/0_sz:%d/%d/%d/%d/%d\n",
			__func__, ctrl_type == CAM_SET_CTRL ? "SET" : "TRY",
			pde_info_pipe->pdo_max_size, pde_info_pipe->pdi_max_size,
			pde_info_pipe->pd_table_offset, pde_info_pipe->meta_cfg_size,
			pde_info_pipe->meta_0_size);
	} else {
		memset(pde_info_pipe, 0, sizeof(*pde_info_pipe));
		dev_dbg(dev, "%s:type[%s] reset pde\n",
			__func__, ctrl_type == CAM_SET_CTRL ? "SET" : "TRY");
	}

	return 0;
}

static int mtk_raw_try_ctrl(struct v4l2_ctrl *ctrl)
{
	struct device *dev;
	struct mtk_raw_pipeline *pipeline;
	struct mtk_cam_resource *res_user;
	struct mtk_cam_resource_config res_cfg;
	int ret = 0;

	pipeline = mtk_cam_ctrl_handler_to_raw_pipeline(ctrl->handler);
	dev = pipeline->raw->devs[pipeline->id];

	switch (ctrl->id) {
	case V4L2_CID_MTK_CAM_RAW_RESOURCE_CALC:
		res_user = (struct mtk_cam_resource *)ctrl->p_new.p;
		ret = mtk_cam_raw_res_store(pipeline, res_user);
		if (ret)
			break;

		ret = mtk_cam_res_copy_fmt_from_user(pipeline, res_user,
						     &res_cfg.sink_fmt);
		if (ret) {
			ret = 0;
			/* only corret the user's input, it may be request-based try and set fmt */
			dev_dbg(dev, "%s:pipe(%d): no sink_fmt from user, not calc res\n",
				__func__, pipeline->id);
			break;
		}

		dev_dbg(dev, "%s:pipe(%d): res ctrl start\n", __func__,
			pipeline->id);
		ret = mtk_cam_raw_try_res_ctrl(pipeline, res_user, &res_cfg,
					       &res_cfg.sink_fmt);
		if (ret)
			break;

		dev_dbg(dev,
				"%s:pipe(%d):streaming(%d), feature_pending(0x%x), feature_active(0x%x)\n",
				__func__, pipeline->id, media_entity_is_streaming(&pipeline->subdev.entity),
				pipeline->feature_pending, pipeline->feature_active);

		dev_dbg(dev, "%s:pipe(%d): res ctrl end\n", __func__,
			pipeline->id);
			break;
	case V4L2_CID_MTK_CAM_RAW_RESOURCE_UPDATE:
		dev_info(dev,
			 "%s:pipe(%d): skip V4L2_CID_MTK_CAM_RAW_RESOURCE_UPDATE: %d\n",
			 __func__, pipeline->id, ctrl->val);
		ret = 0; /* no support */
		break;
	case V4L2_CID_MTK_CAM_TG_FLASH_CFG:
		ret = mtk_cam_tg_flash_try_ctrl(ctrl);
		break;
	case V4L2_CID_MTK_CAM_PDE_INFO:
		ret = mtk_raw_pde_try_set_ctrl(ctrl, CAM_TRY_CTRL);
		break;
	/* skip control value checks */
	case V4L2_CID_MTK_CAM_MSTREAM_EXPOSURE:
	case V4L2_CID_MTK_CAM_FEATURE:
	case V4L2_CID_MTK_CAM_CAMSYS_HW_MODE:
		ret = 0;
		break;
	default:
		ret = mtk_raw_set_res_ctrl(pipeline->raw->devs[pipeline->id],
					   ctrl,
					   &pipeline->try_res_config,
					   pipeline->id);
		break;
	}

	return ret;
}

static int mtk_raw_set_ctrl(struct v4l2_ctrl *ctrl)
{
	struct device *dev;
	struct mtk_raw_pipeline *pipeline;
	int ret = 0;

	pipeline = mtk_cam_ctrl_handler_to_raw_pipeline(ctrl->handler);
	dev = pipeline->raw->devs[pipeline->id];

	switch (ctrl->id) {
	case V4L2_CID_MTK_CAM_RAW_RESOURCE_CALC:
		/**
		 * It also updates V4L2_CID_MTK_CAM_FEATURE and
		 * V4L2_CID_MTK_CAM_RAW_PATH_SELECT to device
		 */
		ret = mtk_cam_raw_set_res_ctrl(ctrl);
		break;
	case V4L2_CID_MTK_CAM_RAW_RESOURCE_UPDATE:
		/**
		 * sensor_mode_update should be reset by driver after the completion of
		 * resource updating (seamless switch)
		 */
		pipeline->sensor_mode_update = ctrl->val;
		dev_info(dev, "%s:pipe(%d):streaming(%d), sensor_mode_update(%d)\n",
			 __func__, pipeline->id, media_entity_is_streaming(&pipeline->subdev.entity),
			 pipeline->sensor_mode_update);
		break;
	case V4L2_CID_MTK_CAM_TG_FLASH_CFG:
		ret = mtk_cam_tg_flash_s_ctrl(ctrl);
		break;
	case V4L2_CID_MTK_CAM_FEATURE:
		pipeline->feature_pending = *ctrl->p_new.p_s64;

		dev_dbg(dev,
			"%s:pipe(%d):streaming(%d), feature_pending(0x%x), feature_active(0x%x)\n",
			__func__, pipeline->id, media_entity_is_streaming(&pipeline->subdev.entity),
			pipeline->feature_pending, pipeline->feature_active);
		ret = 0;
		break;
	case V4L2_CID_MTK_CAM_CAMSYS_HW_MODE:
	{
		pipeline->hw_mode_pending = *ctrl->p_new.p_s64;

		dev_dbg(dev,
			"%s:pipe(%d):streaming(%d), hw_mode(0x%x)\n",
			__func__, pipeline->id, media_entity_is_streaming(&pipeline->subdev.entity),
			pipeline->hw_mode_pending);

		ret = 0;
	}
		break;
	case V4L2_CID_MTK_CAM_PDE_INFO:
		ret = mtk_raw_pde_try_set_ctrl(ctrl, CAM_SET_CTRL);
		break;
	default:
		ret = mtk_raw_set_res_ctrl(pipeline->raw->devs[pipeline->id],
					   ctrl, &pipeline->res_config,
					   pipeline->id);
		break;
	}

	return ret;
}

static const struct v4l2_ctrl_ops cam_ctrl_ops = {
	.g_volatile_ctrl = mtk_raw_get_ctrl,
	.s_ctrl = mtk_raw_set_ctrl,
	.try_ctrl = mtk_raw_try_ctrl,
};

static const struct v4l2_ctrl_config hwn_limit = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_USED_ENGINE_LIMIT,
	.name = "Engine resource limitation",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 1,
	.max = 2,
	.step = 1,
	.def = 2,
};

static const struct v4l2_ctrl_config bin_limit = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_BIN_LIMIT,
	.name = "Binning limitation",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 0,
	.max = 0xfff,
	.step = 1,
	.def = 0,
};

static const struct v4l2_ctrl_config frz_limit = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_FRZ_LIMIT,
	.name = "Resizer limitation",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 70,
	.max = 100,
	.step = 1,
	.def = 100,
};

static const struct v4l2_ctrl_config hwn = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_USED_ENGINE,
	.name = "Engine resource",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 1,
	.max = 2,
	.step = 1,
	.def = 2,
};

static const struct v4l2_ctrl_config bin = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_BIN,
	.name = "Binning",
	.type = V4L2_CTRL_TYPE_BOOLEAN,
	.min = 0,
	.max = 1,
	.step = 1,
	.def = 1,
};

static const struct v4l2_ctrl_config hsf = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_HSF_EN,
	.name = "HSF raw",
	.type = V4L2_CTRL_TYPE_BOOLEAN,
	.min = 0,
	.max = 1,
	.step = 1,
	.def = 0, /* K50/rubens: no working CCU. enable_hsf_raw=1 routes CQ
		   * apply through ccu_apply_cq() -> mtk_ccu_rproc_ipc_send()
		   * (dead CCU), so the CQ never executes and CTL_EN/IMGO base
		   * stay 0. 0 = direct CQ apply: REG_CQ_THR0_BASEADDR +
		   * CTL_CQ_THR0_START in apply_cq().
		   */
};

static const struct v4l2_ctrl_config frz = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_FRZ,
	.name = "Resizer",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 70,
	.max = 100,
	.step = 1,
	.def = 100,
};

static const struct v4l2_ctrl_config raw_path = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_RAW_PATH_SELECT,
	.name = "Raw Path",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 0,
	.max = 7,
	.step = 1,
	.def = 1,
};

static const struct v4l2_ctrl_config hwn_try = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_USED_ENGINE_TRY,
	.name = "Engine resource",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 1,
	.max = 2,
	.step = 1,
	.def = 2,
};

static const struct v4l2_ctrl_config bin_try = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_BIN_TRY,
	.name = "Binning",
	.type = V4L2_CTRL_TYPE_BOOLEAN,
	.min = 0,
	.max = 1,
	.step = 1,
	.def = 1,
};

static const struct v4l2_ctrl_config frz_try = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_FRZ_TRY,
	.name = "Resizer",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 70,
	.max = 100,
	.step = 1,
	.def = 100,
};

static const struct v4l2_ctrl_config res_plan_policy = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_RESOURCE_PLAN_POLICY,
	.name = "Resource planning policy",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 0,
	.max = 10,
	.step = 1,
	.def = 1,
};

static const struct v4l2_ctrl_config res_pixel_rate = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_PIXEL_RATE,
	.name = "Resource pixel rate",
	.type = V4L2_CTRL_TYPE_INTEGER64,
	.min = 0,
	.max = 0xFFFFFFFF,
	.step = 1,
	.def = 0,
};

static const struct v4l2_ctrl_config frame_sync_id = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_SYNC_ID,
	.name = "Frame sync id",
	.type = V4L2_CTRL_TYPE_INTEGER64,
	.min = -1,
	.max = 0x7FFFFFFF,
	.step = 1,
	.def = -1,
};

static const struct v4l2_ctrl_config mtk_feature = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_FEATURE,
	.name = "Mediatek camsys feature",
	.type = V4L2_CTRL_TYPE_INTEGER64,
	.min = 0,
	.max = RAW_FUNCTION_END,
	.step = 1,
	.def = 0,
};

static struct v4l2_ctrl_config cfg_res_ctrl = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_RAW_RESOURCE_CALC,
	.name = "resource ctrl",
	.type = V4L2_CTRL_COMPOUND_TYPES, /* V4L2_CTRL_TYPE_U32,*/
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.max = 0xffffffff,
	.step = 1,
	.dims = {sizeof(struct mtk_cam_resource)},
};

static struct v4l2_ctrl_config cfg_res_update = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_RAW_RESOURCE_UPDATE,
	.name = "resource update",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.min = 0,
	.max = 0xf,
	.step = 1,
	.def = 0,
};

static const struct v4l2_ctrl_config mstream_exposure = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_MSTREAM_EXPOSURE,
	.name = "mstream exposure",
	.type = V4L2_CTRL_TYPE_U32,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.max = 0xFFFFFFFF,
	.step = 1,
	.dims = {sizeof_u32(struct mtk_cam_mstream_exposure)},
};

static const struct v4l2_ctrl_config mtk_cam_tg_flash_enable = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_TG_FLASH_CFG,
	.name = "Mediatek camsys tg flash",
	.type = V4L2_CTRL_COMPOUND_TYPES,
	.flags = V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.max = 0xffffffff,
	.step = 1,
	.dims = {sizeof(struct mtk_cam_tg_flash_config)},
};

static const struct v4l2_ctrl_config cfg_pde_info = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_PDE_INFO,
	.name = "pde information",
	.type = V4L2_CTRL_TYPE_INTEGER,
	.flags = V4L2_CTRL_FLAG_VOLATILE|V4L2_CTRL_FLAG_EXECUTE_ON_WRITE,
	.min = 0,
	.max = 0x1fffffff,
	.step = 1,
	.def = 0,
	/* CAM_TRY_CTRL + CAM_SET_CTRL */
	.dims = {CAM_CTRL_NUM * sizeof_u32(struct mtk_cam_pde_info)},
};

static const struct v4l2_ctrl_config mtk_camsys_hw_mode = {
	.ops = &cam_ctrl_ops,
	.id = V4L2_CID_MTK_CAM_CAMSYS_HW_MODE,
	.name = "Mediatek camsys hardware mode",
	.type = V4L2_CTRL_TYPE_INTEGER64,
	.min = 0,
	.max = 0x7FFFFFFF,
	.step = 1,
	.def = HW_MODE_DEFAULT,
};

void trigger_rawi(struct mtk_raw_device *dev, struct mtk_cam_ctx *ctx,
		signed int hw_scene)
{
#define TRIGGER_RAWI_R6 0x10
#define TRIGGER_RAWI_R2 0x01

	u32 cmd = 0;

	if (mtk_cam_is_stagger_m2m(ctx)) {
		cmd = TRIGGER_RAWI_R6;
	} else if (mtk_cam_is_mstream_m2m(ctx)) {
		if (hw_scene == MTKCAM_IPI_HW_PATH_OFFLINE_M2M)
			cmd = TRIGGER_RAWI_R2;
		else if (hw_scene == MTKCAM_IPI_HW_PATH_OFFLINE_STAGGER)
			cmd = TRIGGER_RAWI_R6;
		pr_info("mstream %s, cmd:%d\n", __func__, cmd);
	} else {
		cmd = TRIGGER_RAWI_R2;
	}

	writel_relaxed(cmd, dev->base + REG_CTL_RAWI_TRIG);
	wmb(); /* TBC */
	dev_info(dev->dev, "RUBENS-RAWI cmd=0x%x rb=0x%x ctl=0x%x m5en=0x%x\n",
		 cmd, readl_relaxed(dev->base + REG_CTL_RAWI_TRIG),
		 readl_relaxed(dev->base + REG_CTL_EN),
		 readl_relaxed(dev->base + REG_CTL_MOD5_EN));
}

/*stagger case seamless switch case*/
void dbload_force(struct mtk_raw_device *dev)
{
	u32 val;

	val = readl_relaxed(dev->base + REG_CTL_MISC);
	writel_relaxed(val | CTL_DB_LOAD_FORCE, dev->base + REG_CTL_MISC);
	writel_relaxed(val | CTL_DB_LOAD_FORCE, dev->base_inner + REG_CTL_MISC);
	wmb(); /* TBC */
	dev_info(dev->dev, "%s: 0x%x->0x%x\n", __func__,
		val, val | CTL_DB_LOAD_FORCE);
}

static void rubens_stats_dump_work(struct work_struct *work)
{
	if (rubens_stats_va) {
		print_hex_dump(KERN_INFO, "RUBENS-STATS AAHO ",
			       DUMP_PREFIX_OFFSET, 16, 4,
			       rubens_stats_va + RUBENS_ST_AAHO, 0x100, false);
		print_hex_dump(KERN_INFO, "RUBENS-STATS AFO  ",
			       DUMP_PREFIX_OFFSET, 16, 4,
			       rubens_stats_va + RUBENS_ST_AFO, 0x60, false);
		print_hex_dump(KERN_INFO, "RUBENS-STATS TNC  ",
			       DUMP_PREFIX_OFFSET, 16, 4,
			       rubens_stats_va + RUBENS_ST_TNCSBO, 0x40, false);
	}
	if (++rubens_stats_dumps < 12)
		schedule_delayed_work(&rubens_stats_dwork, msecs_to_jiffies(500));
}

/*
 * RUBENS mainline: kernel-side minimal CQ composer.
 *
 * The vendor design sends CAM_CMD_FRAME to the CCD via rpmsg, and a
 * userspace daemon (libccd.so) reads it, composes the CQ descriptor table
 * in the shared work buffer, and ACKs back with the descriptor offsets.
 * On mainline there is no daemon, so we compose a minimal but complete
 * table here and let the existing apply_cq()/SCQ machinery drive the raw
 * engine. Register set mirrors the vendor per-module tables (reversed
 * from libccd.so; offsets cross-checked against mtk_cam-regs.h):
 *
 *   TG (0x700): SEN_MODE, VF_CON, GRAB_PXL, GRAB_LIN, PATH_CFG,
 *               (crop x/y/w/h) — without GRAB/framesize the TG never
 *               produces valid frames.
 *   TG_DCIF_CTL (0x75c): DCIF enable for the seninf passthrough.
 *   AA (0x2840): AAO block window (reg 0x10/0x14 pattern: enable +
 *               win_x/win_y/width/height run from the module base).
 *   CTL module enables (0x0000..0x0014): AAO + IMGO + their FBC.
 *   DMA bases: IMGO_R1 (0x4880) and AAO_R1 (0x4a40) CON0/CON1
 *              (base addr lsb/msb) plus xsize/ysize.
 *
 * Returns the main descriptor table size in bytes (or 0 on failure).
 */
/* K50: the vendor only writes the TG block (0x700..0x77f) in its very
 * first composed table; every later per-frame table leaves the TG
 * alone.  Rewriting TG_SEN_MODE/TG_VF_CON on every frame restarts the
 * TG state machine, which is what makes it latch exactly one frame
 * and then stop.  Keep the vendor behaviour by default.
 */
static int p_tg_initial_only = 1;
module_param(p_tg_initial_only, int, 0644);
MODULE_PARM_DESC(p_tg_initial_only, "K50: write the TG block only on the first compose");
static int rubens_compose_seq;

/* K50 (12-13): a re-opened stream reported frame_seq_no 0 on every
 * frame_done (req(0) not found, 30/s), so every completion was dropped and
 * the second open delivered nothing.  The hardware SEQ is written from this
 * counter, which lives across streams; restart it with the stream.
 */
void rubens_reset_compose_seq(void)
{
	rubens_compose_seq = 0;
}

/* p_fseq_write: 1 = legacy constant 1 at REG_FRAME_SEQ_NUM (0x4994);
 * 2 = vendor-like incrementing frame sequence.  The vendor steady-state
 * table (logs/hyperos/tables/cq_template.txt row 149) writes 0x117b, then
 * 0x117d on the next dump -- a live per-frame counter, not a constant.
 * Leaving 0x4994 frozen is the most plausible reason the frame handshake
 * never advances.
 */
/* K50 fps (12-06): REG_FRAME_SEQ_NUM must carry the SAME sequence number
 * the driver uses for the request-less s_data, otherwise the FRAME_DONE
 * lookup in mtk_camsys_frame_done() misses every frame (observed hw seq
 * advancing on its own counter while s_data uses another one) and the
 * buffer is never retired.  p_fseq_write >= 2 therefore writes
 * s_data->frame_seq_no; 1 keeps the legacy constant. */
static inline u32 rubens_fseq_val(
	struct mtk_cam_request_stream_data *s_data)
{
	(void)s_data;
	return (p_fseq_write >= 2) ? (u32)(rubens_compose_seq + 1) : 1u;
}

/* K50 M2M: in offline-M2M the frame is read from DRAM through the RAWI_R2
 * input engine.  In the vendor stack libccd/HAL owns that descriptor; the
 * online preview table this port replays never touches REG_RAWI_R2_*, so a
 * triggered M2M frame has no input source at all (MOD5_REQ stays 0 and no
 * FRAME_DONE ever arrives).  p_rawi_dma appends a RAWI_R2 DMA block built
 * from the queued rawi-2 buffer (frame_params.img_ins[0]).
 */
static int p_rawi_dma;
module_param(p_rawi_dma, int, 0644);
MODULE_PARM_DESC(p_rawi_dma, "K50 M2M: program RAWI_R2 from img_ins[0]");
static int p_rawi_con0 = 0x10000A00;
module_param(p_rawi_con0, int, 0644);
MODULE_PARM_DESC(p_rawi_con0, "K50 M2M: RAWI_R2 CON0 value");
static int p_rawi_tail;
module_param(p_rawi_tail, int, 0644);
MODULE_PARM_DESC(p_rawi_tail, "K50 M2M: emit all 10 RAWI_R2 words");

/* Last rawi-2 buffer queued on the OUTPUT node (see mtk_cam.c). */
static dma_addr_t rubens_rawi_iova;
static u32 rubens_rawi_size;

void rubens_set_rawi_iova(dma_addr_t iova, u32 size)
{
	rubens_rawi_iova = iova;
	rubens_rawi_size = size;
}

/* 2026-11-26: "last write wins" 去重。实测（logs/kmsg_cq1_dump.log）我方 MAIN
 * 表 150 条里有 60 条 (reg,cnt) 与前面的重复，且**后一条的值与厂商 fdump 一致**
 * （前一条是我们自己早先写入的旧值）——即硬件最终生效的是后一条。这里把重复
 * 描述符里"先出现的那条"整条删掉（值区不动，成为垃圾），寄存器最终状态不变，
 * 只是不再产生 60 条冗余写。仅当 p_dedup_cq=2 时启用。
 */
static int rubens_cq_dedup_last(struct mtk_cq_desc *base, struct mtk_cq_desc *end,
				struct mtk_cq_desc **new_end)
{
	struct mtk_cq_desc *d, *e, *w = base;
	int dropped = 0;

	for (d = base; d < end; d++) {
		u32 off = (d->ctrl & 0xffff) |
			  (((d->ctrl >> MTK_CQ_DESC_ADDR_H_S) & 0x1f) << 16);
		u32 cnt = ((d->ctrl & MTK_CQ_DESC_COUNT_MASK) >>
			   MTK_CQ_DESC_COUNT_S) + 1;
		int dup = 0;

		for (e = d + 1; e < end; e++) {
			u32 eoff = (e->ctrl & 0xffff) |
				   (((e->ctrl >> MTK_CQ_DESC_ADDR_H_S) & 0x1f) << 16);
			u32 ecnt = ((e->ctrl & MTK_CQ_DESC_COUNT_MASK) >>
				    MTK_CQ_DESC_COUNT_S) + 1;

			if (eoff == off && ecnt == cnt) {
				dup = 1;
				break;
			}
		}
		if (dup) {
			dropped++;
			continue;
		}
		if (w != d)
			*w = *d;
		w++;
	}
	*new_end = w;
	return dropped;
}

unsigned int mtk_cam_compose_raw_cq(struct mtk_raw_device *dev,
				    struct mtk_cam_request_stream_data *s_data,
				    struct mtk_cam_working_buf_entry *buf_entry)
{
	struct mtk_cq_builder b;
	struct mtk_cam_video_device *main_node;
	struct mtk_cam_buffer *main_buf;
	struct v4l2_format *f;
	u32 w, h;
	u32 raw_base;
	unsigned int desc_size = 0;
	u32 val[5];
	u32 st[7];
	u32 stats_lo, stats_hi;
	int i;

	if (!buf_entry || !buf_entry->buffer.va || !buf_entry->buffer.iova ||
	    !s_data)
		return 0;

	/* Kernel VA of the buffer for the fault hook DRAM dump (iommu maps
	 * iova->pa non-linearly here: iova 0x3f4f00000 = pa 0x160700000).
	 */
	rubens_cq_va = buf_entry->buffer.va;
	rubens_aao_va = buf_entry->meta_buffer.va;
	rubens_aao_size = buf_entry->meta_buffer.size;
	rubens_cq_size = buf_entry->buffer.size;

	main_node = &dev->pipeline->vdev_nodes[MTK_RAW_MAIN_STREAM_OUT -
					       MTK_RAW_SINK_NUM];
	main_buf = mtk_cam_s_data_get_vbuf(s_data, MTK_RAW_MAIN_STREAM_OUT);
	if (!main_buf) {
		/*
		 * CAM_YUV-only streaming: only a yuvo node is streaming, so
		 * there is no main-stream buffer.  Fall back to the YUV output
		 * buffer - with p_yuv_vb2 the CAM_YUV ORIDMA outputs are pointed
		 * at it and the yuvo node delivers the frames.
		 */
		main_buf = mtk_cam_s_data_get_vbuf(s_data, MTK_RAW_YUVO_1_OUT);
		if (main_buf) {
			main_node = &dev->pipeline->vdev_nodes
				[MTK_RAW_YUVO_1_OUT - MTK_RAW_SINK_NUM];
			dev_dbg(dev->dev,
				 "RUBENS-KCQ no main-stream buffer: using yuvo-1\n");
		}
	}
	if (!main_buf) {
		dev_dbg(dev->dev, "RUBENS-KCQ no main-stream buffer, skip\n");
		return 0;
	}

	/* Register addresses in CQ descriptors are ABSOLUTE physical
	 * addresses (vendor finalize: DAT_0010db78[pipe] 0x1a030000
	 * + module offset + reg offset; the camsv set_tg_* tables use
	 * absolute addresses the same way, e.g. 0x1a110100).
	 * Recover this raw device's physical base from its resource.
	 */
	{
		struct resource *res = platform_get_resource(
			to_platform_device(dev->dev), IORESOURCE_MEM, 0);

		if (!res) {
			dev_dbg(dev->dev, "RUBENS-KCQ no mem resource, skip\n");
			return 0;
		}
		raw_base = (u32)res->start;
	}

	f = &main_node->active_fmt;
	w = f->fmt.pix_mp.width;
	h = f->fmt.pix_mp.height;

	/* kept for the fault-hook DRAM dump and the compose log */
	rubens_imgo_iova = main_buf->daddr;
	rubens_aao_iova = buf_entry->meta_buffer.iova;
	rubens_w = w;
	rubens_h = h;

	b.desc = (struct mtk_cq_desc *)buf_entry->buffer.va;
	b.desc_start = b.desc;
	b.is_sub = 0;	/* K50: MAIN table (p_main_head filter needs this) */
	b.values_end = (u32 *)((u8 *)buf_entry->buffer.va +
			       buf_entry->buffer.size);
	b.values = b.values_end;
	b.desc_iova = buf_entry->buffer.iova;
	b.values_end_iova = buf_entry->buffer.iova + buf_entry->buffer.size;

	/* raw_cq_debug=1: minimal probe table — two magic writes to the
	 * unused TG_XENON_FLASH_CTL reg (0x780), one with ABSOLUTE
	 * register encoding (ctrl[31:27]=3), one with RELATIVE encoding
	 * (ctrl[31:27]=0, offset only). Whichever value survives in the
	 * register identifies the engine's address model. Runtime
	 * switchable, no reflash needed.
	 */
	if (raw_cq_debug) {
		/* Enable the pipe the way the vendor's first table does
		 * (captured from Android): CTL_EN=0x15, EN2=1, MOD5_EN=0x7ff,
		 * MOD6_EN=0x08, then the magic write to raw-A 0x780.
		 * NOTE: never emit a page-0 (0x1a000xxx = camisp top) desc —
		 * clobbering CAMSYS control there kills the pipe.
		 */
		val[0] = 0x15;                  /* 0x000 CTL_EN */
		val[1] = 0x1;                   /* 0x004 EN2 */
		val[2] = 0;                     /* 0x008 */
		val[3] = 0;                     /* 0x00c */
		val[4] = 0x7ff;                 /* 0x010 MOD5_EN */
		if (!mtk_cq_append(&b, raw_base + 0x000, val, 5))
			goto fail;
		val[0] = 0x08;                  /* 0x014 MOD6_EN */
		if (!mtk_cq_append(&b, raw_base + 0x014, val, 1))
			goto fail;
		/* Probe target must be a REAL writable register: 0x780 may be
		 * unimplemented (reads 0 regardless). Write a recognizable
		 * value into MOD5_EN (0x010) and read it back.
		 */
		val[0] = 0x155;                 /* MOD5_EN marker */
		if (!mtk_cq_append(&b, raw_base + 0x010, val, 1))
			goto fail;
		val[0] = 0x12345678;            /* second marker */
		if (!mtk_cq_append(&b, raw_base + 0x0a4, val, 1))
			goto fail;
		mtk_cq_desc_end(&b);

		desc_size = (u8 *)b.desc - (u8 *)buf_entry->buffer.va;
		buf_entry->cq_desc_offset = 0;
		buf_entry->cq_desc_size = desc_size;
		/* Also publish the probe table as the SCQ sub table: the
		 * vendor's SUB2 always points at a real (252-byte) table;
		 * with SUB2 size 0 the SCQ engine may never start its loop.
		 */
		buf_entry->sub_cq_desc_offset = 0;
		buf_entry->sub_cq_desc_size = desc_size;
		dev_dbg(dev->dev, "RUBENS-KCQ DEBUG table: size=%d\n",
			 desc_size);
		/* Alias check: the composed table must land in DRAM where the
		 * CQ engine fetches it.  Dump the first descriptors (va side)
		 * and drop a magic at +0x1000 so the same bytes can be read
		 * back through /dev/mem at the iova's physical address.
		 */
		{
			u32 *p = (u32 *)buf_entry->buffer.va;

			dev_dbg(dev->dev,
				 "RUBENS-CQALIAS va=%px iova=%pad d0=%08x/%08x/%08x d1=%08x/%08x/%08x\n",
				 p, &buf_entry->buffer.iova, p[0], p[1], p[2],
				 p[3], p[4], p[5]);
			if (buf_entry->buffer.size > 0x1004) {
				p[0x400] = 0xc0ffee00;
				dev_dbg(dev->dev,
					 "RUBENS-CQALIAS magic va+0x1000=%08x (readback %08x)\n",
					 0xc0ffee00, p[0x400]);
			}
		}
		rubens_compose_done_cnt++;
	return desc_size;
	}

	/* CAMCTL control head (vendor servant_config_camctl writes this
	 * as the first chunk of every table): master enables + DMA
	 * enables + MISC + interrupt block. Values via module params so
	 * they can be swept at runtime.
	 */
	{
		u32 ctl[27];

		/* Vendor ground truth: 0x000..0x014 are written as ONE
		 * six-value descriptor {0x15, 7, 0x5ffffc, 0, 0x7ff, 8}.
		 * Writing MOD6_EN in a separate descriptor did not land.
		 */
		memset(ctl, 0, sizeof(ctl));
		/* 0x000 CTL_EN: with a PMRG block present the vendor also sets
		 * bit14 (0x4000) in the same CQ, so keep them together. */
		ctl[0] = p_ctl_en_raw ? p_ctl_en_raw :
			(p_imgo ?
			(p_imgo_ctl_en | (p_pmrg_mode == 1 ? 0x4000 : 0)) :
			p_ctl_en);
		ctl[1] = p_en2;         /* 0x004 EN2 = 7 */
		ctl[2] = (u32)p_head2;   /* 0x008 */
		ctl[3] = 0;             /* 0x00c */
		ctl[4] = p_mod5;        /* 0x010 MOD5_EN = 0x7ff */
		ctl[5] = p_mod6;        /* 0x014 MOD6_EN = 0x08 */
		/* Round 19: remember the head we are about to hand to the CQ so
		 * the p_page_dump readback can be diffed word by word. */
		memcpy(rubens_head_intent, ctl,
		       sizeof(rubens_head_intent[0]) * 6);
		rubens_head_intent_n = 6;
		/* libccd (servant_config_camctl @0x28a00) requests a 44-byte
		 * chunk = an 11-word CAMCTL head covering 0x000..0x028, with
		 * word[6](0x018) receiving bit10/bit1 via bfi.  Our composer has
		 * only ever written the first six words, so 0x018..0x028 stay at
		 * their reset values.  p_head_ext replays them verbatim so the
		 * missing head words can be tested one variable at a time. */
		if (p_head_ext && *p_head_ext) {
			unsigned int e[5] = { 0, 0, 0, 0, 0 };
			int n = sscanf(p_head_ext, "%x,%x,%x,%x,%x",
				       &e[0], &e[1], &e[2], &e[3], &e[4]);

			if (n > 0) {
				memcpy(&ctl[6], e, sizeof(e));
				memcpy(rubens_head_intent, ctl,
				       sizeof(rubens_head_intent));
				rubens_head_intent_n = 11;
				if (!mtk_cq_append(&b, raw_base + 0x000, ctl, 11))
					goto fail;
				dev_dbg(dev->dev,
					 "RUBENS-HEAD ext=%08x/%08x/%08x/%08x/%08x\n",
					 e[0], e[1], e[2], e[3], e[4]);
			} else if (!mtk_cq_append(&b, raw_base + 0x000, ctl, 6)) {
				goto fail;
			}
		} else if (!mtk_cq_append(&b, raw_base + 0x000, ctl, 6)) {
			goto fail;
		}

		/* K50: the twin CAM_YUV bank (page 5, raw_base + 0x20000 =
		 * 0x1a050000) - libccd's raw compose lights it with a 5-word
		 * head (see lens2 report-1031/libccd-camctl-head.md #2), and
		 * the SUB table carries the same values captured from a MIUI
		 * camera CQ.  1 = replay the MIUI-captured values into the
		 * MAIN table. */
		if (p_yuv_main) {
			u32 yv[5];

			yv[0] = 1;              /* yuv CTL_EN */
			yv[1] = (u32)p_yuv_en2; /* 0x7f */
			yv[2] = 0x1e77f;        /* yuv 0x008 */
			yv[3] = 0x7e05bcf;      /* yuv 0x00c */
			yv[4] = (u32)p_yuv_mod5;/* 0x7ffffff */
			if (!mtk_cq_append(&b, raw_base + 0x20000, yv, 5))
				goto fail;
			dev_dbg(dev->dev, "RUBENS-YUVMAIN wrote 5 words at +0x20000\n");
		}

		/* MISC block 0x060..0x0a0 (17 regs): MISC=0x80014,
		 * DUAL_SEL (0x90) = 0x10000 for single-branch. */
		memset(ctl, 0, sizeof(ctl));
		ctl[0] = p_misc ? (u32)p_misc : 0x80014;
		ctl[12] = 0x10000;
		dev_dbg(dev->dev, "RUBENS-CAMCTL misc=0x%08x (%s)\n", ctl[0],
			 p_misc ? "p_misc" : "vendor");
		if (!mtk_cq_append(&b, raw_base + 0x060, ctl, 17))
			goto fail;

		ctl[0] = (u32)p_fbc_rcnt;                 /* 0x0a4 FBC_RCNT_INC (vendor) */
		if (p_fbc_inc >= 1 &&
		    !mtk_cq_append(&b, raw_base + 0x0a4, ctl, 1))
			goto fail;

		/* INT block 0x100..0x168 (26 regs): keep the kernel's own
		 * INT6/INT7 enables so CQ_DONE keeps arriving.
		 * INT2_EN (0x110, word 4) was left at 0 by this composer while
		 * libccd writes 0x100 = AFO_DONE_ST there.  With the bit masked
		 * the IRQ handler can never see AFO completion, which made the
		 * "no irq_type 4" observation meaningless as a pass criterion.
		 * Match the vendor now (overridable through p_int2_en). */
		memset(ctl, 0, sizeof(ctl));
		ctl[0] = VS_INT_ST | SOF_INT_ST | TG_VS_INT_ORG_ST |
			 HW_PASS1_DON_ST | SW_PASS1_DON_ST | DCIF_SOF_INT_EN |
			 DCIF_SUB_SOF_INT_EN;
		ctl[4] = (u32)p_int2_en;   /* 0x110 INT2_EN: AFO_DONE_ST (vendor) */
		ctl[20] = 1;            /* 0x150 INT6_EN: CQ_THR0_DONE */
		ctl[24] = BIT(10);      /* 0x160 INT7_EN */
		dev_dbg(dev->dev, "RUBENS-INTEN en=0x%08x int2=0x%08x int6=%u int7=0x%x\n",
			 ctl[0], ctl[4], ctl[20], ctl[24]);
		if (!mtk_cq_append(&b, raw_base + 0x100, ctl, 26))
			goto fail;
	}

	/* Vendor raw-CQ register replay (see rubens_kcq_tbl): TG, AA/AE/AWB
	 * config, LSC/AA windows, histogram tables and the TSF/LTM/AF/TNC
	 * stat blocks, exactly as the vendor initial table programmed them.
	 * The DMA *base* registers are excluded and set to our own buffers
	 * below.
	 */
	for (i = 0; i < ARRAY_SIZE(rubens_kcq_tbl); i++) {
		if (!p_statcfg && rubens_kcq_tbl[i].off >= 0x1040)
			continue;
		if (p_tg_initial_only && rubens_compose_seq &&
		    rubens_kcq_tbl[i].off >= 0x0700 &&
		    rubens_kcq_tbl[i].off < 0x0780)
			continue;
		if (!mtk_cq_append(&b, raw_base + rubens_kcq_tbl[i].off,
				   &rubens_kcq_vals[rubens_kcq_tbl[i].idx],
				   rubens_kcq_tbl[i].cnt))
			goto fail;
	}

	/* K50: geometry words are the only size-dependent words in the whole
	 * curated table (verified with tmp/geomdiff.py against the vendor
	 * 4000x3000 force-dump): 0x0880 w1/w2, 0x1000 w1/w2, 0x0940 w0/w1 and
	 * 0x1040 w52 are (w-1)/h/(w/2-1)/(h-1) while every other word is
	 * constant.  The vendor recomposes them per frame from libccd, so the
	 * literals in rubens_kcq_vals[] (photo scenario, 4640x3472) are fine
	 * for it but wrong for us: P1 would wait for a frame the TG never
	 * delivers.  Rewrite them from the streaming format here, after the
	 * replay so these win.
	 */
	if (p_geom_auto && w && h) {
		u32 g[2];
		u32 g2[8];
		u32 tail;

		g[0] = (w - 1) << 16;
		g[1] = h;
		if (!mtk_cq_append(&b, raw_base + 0x0884, g, 2))
			goto fail;
		if (!mtk_cq_append(&b, raw_base + 0x1004, g, 2))
			goto fail;

		g[0] = ((w / 2) - 1) << 16;
		g[1] = (h - 1) << 16;
		if (!mtk_cq_append(&b, raw_base + 0x0940, g, 2))
			goto fail;

		tail = ((h - 1) << 16) | (w - 1);
		if (!mtk_cq_append(&b, raw_base + 0x1040 + 52 * 4, &tail, 1))
			goto fail;

		/* P1 window/size words (see p_p1_geo). */
		if (p_p1_geo) {
			u32 p1[5];

			p1[0] = ((u32)(h / 8) << 16) | (u32)(w / 10);
			if (!mtk_cq_append(&b, raw_base + 0x2308, p1, 1))
				goto fail;

			p1[0] = 0x0000003f;
			p1[1] = 0x07000900;
			p1[2] = ((u32)(w / 10) - 1) << 16;
			p1[3] = ((u32)(h / 8) - 1) << 16;
			if (!mtk_cq_append(&b, raw_base + 0x231c, p1, 4))
				goto fail;

			p1[0] = ((u32)h << 16) | (u32)w;
			p1[1] = 0x0000000f;
			p1[2] = 0x00000022;
			p1[3] = 0;
			p1[4] = 0;
			if (!mtk_cq_append(&b, raw_base + 0x236c, p1, 5))
				goto fail;

			p1[0] = ((u32)w - 1) << 16;
			p1[1] = ((u32)h - 1) << 16;
			if (!mtk_cq_append(&b, raw_base + 0x2410, p1, 2))
				goto fail;

			dev_dbg(dev->dev,
				 "RUBENS-P1GEO %ux%u 0x2308=%08x 0x231c=%08x/%08x 0x236c=%08x 0x2410=%08x/%08x\n",
				 (u32)w, (u32)h, ((u32)(h / 8) << 16) | (u32)(w / 10),
				 ((u32)(w / 10) - 1) << 16, ((u32)(h / 8) - 1) << 16,
				 ((u32)h << 16) | (u32)w, ((u32)w - 1) << 16,
				 ((u32)h - 1) << 16);
		}

		/* K50: the 0x2180 block is a second geometry carrier (AA/AF
		 * statistics window size).  The literal table holds the photo
		 * scenario 4640x3472, which makes P1 wait for a window the TG
		 * never delivers.  Formulas verified against the vendor
		 * 4000x3000 and 4000x2256 force-dumps:
		 *   0x2184 = (2<<16)|(w/32)   0x2188 = (2<<16)|(h/32)
		 *   0x218c = 0x2190 = ((w/32)<<16)|(h*33/1000)
		 *   0x219c = (w<<16)|h        0x2180 = 0x70400000
		 */
		if (!p_geom2180)
			goto geom2180_done;
		g2[0] = 0x70400000;
		g2[1] = (2 << 16) | (w / 32);
		g2[2] = (2 << 16) | (h / 32);
		g2[3] = ((w / 32) << 16) | (h * 33 / 1000);
		g2[4] = g2[3];
		g2[5] = 0x1b;
		g2[6] = 0;
		g2[7] = (w << 16) | h;
		if (!mtk_cq_append(&b, raw_base + 0x2180, g2, 8))
			goto fail;
geom2180_done:

		dev_dbg(dev->dev,
			 "RUBENS-GEOM %ux%u -> 0x884=%08x/%08x 0x940=%08x/%08x 0x1040+52=%08x\n",
			 w, h, (w - 1) << 16, h, ((w / 2) - 1) << 16,
			 (h - 1) << 16, tail);
		/* K50: mirror the same geometry into the shadow bank by a
		 * direct CPU write.  A CQ descriptor cannot reach it: the CQ
		 * engine masks the offset to the 32K register window, so
		 * raw_base+0x8000+0x884 aliases raw_base+0x884.
		 */
		if (p_geom_inner) {
			writel_relaxed((w - 1) << 16, dev->base_inner + 0x0884);
			writel_relaxed(h, dev->base_inner + 0x0888);
			writel_relaxed((w - 1) << 16, dev->base_inner + 0x1004);
			writel_relaxed(h, dev->base_inner + 0x1008);
			writel_relaxed(((w / 2) - 1) << 16, dev->base_inner + 0x0940);
			writel_relaxed((h - 1) << 16, dev->base_inner + 0x0944);
			writel_relaxed(((h - 1) << 16) | (w - 1),
				       dev->base_inner + 0x1040 + 52 * 4);
			wmb();
			dev_dbg(dev->dev, "RUBENS-GEOM inner cpu 0x884=%08x/%08x 0x940=%08x/%08x\n",
				 (w - 1) << 16, h, ((w / 2) - 1) << 16, (h - 1) << 16);
		}
	}

	if (p_dbdis) {
		writel_relaxed(readl_relaxed(dev->base + REG_TG_PATH_CFG) | BIT(8),
			       dev->base + REG_TG_PATH_CFG);
		writel_relaxed(readl_relaxed(dev->base_inner + REG_TG_PATH_CFG) | BIT(8),
			       dev->base_inner + REG_TG_PATH_CFG);
		wmb();
		dev_dbg(dev->dev, "RUBENS-DBDIS 0x710 outer=%08x inner=%08x\n",
			 readl_relaxed(dev->base + REG_TG_PATH_CFG),
			 readl_relaxed(dev->base_inner + REG_TG_PATH_CFG));
	}

	/* K50: the vendor TG block in rubens_kcq_vals[] carries the photo
	 * scenario grab window (GRAB_PXL=0x12200000 = 4640 wide, GRAB_LIN=
	 * 0x0d900000 = 3472 high) which does not match a 1920x1080 stream.
	 * The vendor never has to fix this because libccd recomposes the TG
	 * block per frame; our kernel composer replays it verbatim, so the
	 * TG grabs 4640x3472 from a 1920x1080 sensor stream.  Rewrite the
	 * window from the streaming format here, after the replay so it
	 * wins.  Layout (mtk_cam-sv.c:1458 mtk_cam_sv_cal_cfg_info):
	 *   pxl = ((w + x) << 16) | x ;  lin = ((h + y) << 16) | y
	 */
	if (p_tg_grab && !(p_tg_initial_only && rubens_compose_seq)) {
		u32 gw = p_tg_grab_w ? (u32)p_tg_grab_w : w;
		u32 gh = p_tg_grab_h ? (u32)p_tg_grab_h : h;
		u32 grab[2];

		grab[0] = (gw << 16) | 0;
		grab[1] = (gh << 16) | 0;
		if (!mtk_cq_append(&b, raw_base + REG_TG_SEN_GRAB_PXL,
				   grab, 2)) {
			dev_dbg(dev->dev, "RUBENS-TGGRAB append failed\n");
			goto fail;
		}
		dev_dbg(dev->dev,
			 "RUBENS-TGGRAB pxl=0x%x lin=0x%x (%ux%u)\n",
			 grab[0], grab[1], gw, gh);
	}

	/* K50: TG_SEN_MODE pixel-mode override (see p_tg_sen). Appended after
	 * the TG block replay so it wins. */
	if (p_tg_sen) {
		u32 sen = (u32)p_tg_sen;

		if (!mtk_cq_append(&b, raw_base + REG_TG_SEN_MODE, &sen, 1)) {
			dev_dbg(dev->dev, "RUBENS-TGSEN append failed\n");
			goto fail;
		}
		dev_dbg(dev->dev, "RUBENS-TGSEN mode=0x%08x\n", sen);
	}

	/* K50 Round 65b: keep TG_VFDATA_EN low inside the initial CQ, exactly
	 * like the vendor table, and let p_vendson / stream_on() raise it after
	 * the DB reload.  See p_vf_cq.
	 */
	if (p_vf_cq >= 0 && !rubens_compose_seq) {
		u32 vfc = (u32)p_vf_cq;

		if (!mtk_cq_append(&b, raw_base + REG_TG_VF_CON, &vfc, 1)) {
			dev_dbg(dev->dev, "RUBENS-VFCQ append failed\n");
			goto fail;
		}
		dev_dbg(dev->dev, "RUBENS-VFCQ 0x704=%08x\n", vfc);
	}

	/* K50: ULC input DMA bases (see p_ulc_in).  Every CQ table we decoded
	 * (vendor main-photo2, full 69-block replay, libccd's 13 descriptors)
	 * leaves BPCI_R1/R2/R3, AAI_R1 and RAWI_R6 without a base, yet the ULC
	 * controller sits in REQ=1/RDY=0 and never issues a command.  Point
	 * them at our own statistics buffer so the descriptors the ULC wants
	 * to fetch have somewhere real to land. */
	if (p_ulc_in) {
		static const u32 ulc_in[] = { 0x4640, 0x4680, 0x46c0, 0x4780 };
		u32 uin[4];
		unsigned int k;

		if (!rubens_stats_dma &&
		    dma_alloc_coherent(dev->dev, RUBENS_STATS_SIZE,
				       &rubens_stats_dma, GFP_KERNEL) == NULL)
			rubens_stats_dma = 0;

		if (rubens_stats_dma) {
			for (k = 0; k < ARRAY_SIZE(ulc_in); k++) {
				u32 off = (k + 1) * 0x1000;

				uin[0] = (u32)((rubens_stats_dma + off) &
					       0xffffffff);
				uin[1] = (u32)((rubens_stats_dma + off) >> 32) &
					 0xf;
				uin[2] = 0;
				uin[3] = 0;
				if (!mtk_cq_append(&b, raw_base + ulc_in[k],
						   uin, 4))
					goto fail;
			}
			uin[0] = (u32)((rubens_stats_dma + 0x5000) &
				       0xffffffff);
			uin[1] = (u32)((rubens_stats_dma + 0x5000) >> 32) & 0xf;
			if (!mtk_cq_append(&b, raw_base + 0x4800, uin, 2))
				goto fail;
			/* mode 2: the rest of the ULC input group from the
			 * vendor register table (PDI_R1, CACI_R1, CQI_R1..R4).
			 * Scratch slots 0xc000..0xe800 stay clear of the stats
			 * regions the outputs use. */
			if (p_ulc_in >= 2) {
				static const u32 ulc_in2[] = {
					0x4700, 0x47c0,
					0x4410, 0x4480, 0x44f0, 0x4560,
				};
				u32 off2 = 0xc000;

				for (k = 0; k < ARRAY_SIZE(ulc_in2); k++) {
					uin[0] = (u32)((rubens_stats_dma +
							off2) & 0xffffffff);
					uin[1] = (u32)((rubens_stats_dma +
							off2) >> 32) & 0xf;
					uin[2] = 0;
					uin[3] = 0;
					if (!mtk_cq_append(&b,
							   raw_base + ulc_in2[k],
							   uin, 4))
						goto fail;
					off2 += 0x800;
				}
			}
			dev_dbg(dev->dev,
				 "RUBENS-ULCIN bpci/aai/rawi6 -> %08x (+0x1000..0x5000)\n",
				 (u32)rubens_stats_dma);
		}
	}

	/* AA block table (vendor 0x2840, 119 words). */
	if (p_statcfg &&
	    !mtk_cq_append(&b, raw_base + 0x2840, rubens_aa_tbl,
			   ARRAY_SIZE(rubens_aa_tbl)))
		goto fail;

	/* Remaining vendor page-3 blocks our curated table omitted. 0x45d0 is a
	 * coefficient DMA base+msb pair pointing into libccd's buffer; retarget
	 * it at a zeroed scratch block like the CAM_YUV base pairs. */
	if (p_raw_extra) {
		if (!rubens_raw_extra_va) {
			/* 15 rows x 2048 words x 4 B = 122880 B is what the
			 * 0x45d0 descriptor asks for; 64 KB made the fetch run
			 * off the end of the block. */
			rubens_raw_extra_va = dma_alloc_coherent(dev->dev, SZ_128K,
						&rubens_raw_extra_dma, GFP_KERNEL);
			if (rubens_raw_extra_va)
				memset(rubens_raw_extra_va, 0, SZ_128K);
		}
		for (i = 0; i < RUBENS_RAW_EXTRA_TBL_NUM; i++) {
			const struct rubens_yuv_main_block *e =
				&rubens_raw_extra_tbl[i];
			u32 tmp[8];

			if (e->off == 0x2570 && e->cnt >= 5 && p_win_mode) {
				u32 w2 = (u32)w / 2;
				u32 h2 = (u32)h / 2;

				memcpy(tmp, e->vals, 5 * sizeof(u32));
				tmp[0] = ((u32)h << 16) | w2;
				tmp[1] = (h2 << 16) | w2;
				tmp[2] = (w2 - 1) << 16;
				tmp[3] = (h2 - 1) << 16;
				tmp[4] = 0x0c92;
				if (!mtk_cq_append(&b, raw_base + e->off, tmp,
						   e->cnt))
					goto fail;
				dev_dbg(dev->dev,
					 "RUBENS-WIN mode=1 %ux%u win=%08x/%08x\n",
					 (u32)w, (u32)h, tmp[2], tmp[3]);
				continue;
			}
			if (e->off != RUBENS_RAW_EXTRA_DMA_BASE_REG) {
				if (!mtk_cq_append(&b, raw_base + e->off,
						   e->vals, e->cnt))
					goto fail;
				continue;
			}
			if (!p_raw_extra_dma || !rubens_raw_extra_va ||
			    e->cnt > ARRAY_SIZE(tmp))
				continue;
			memcpy(tmp, e->vals, e->cnt * sizeof(u32));
			tmp[0] = (u32)rubens_raw_extra_dma;
			tmp[1] = (u32)((u64)rubens_raw_extra_dma >> 32);
			if (!mtk_cq_append(&b, raw_base + e->off, tmp, e->cnt))
				goto fail;
		}
		dev_dbg(dev->dev, "RUBENS-RAW extra replay: %zu blocks aux=0x%llx\n",
			 (size_t)RUBENS_RAW_EXTRA_TBL_NUM, (u64)rubens_raw_extra_dma);
	}

	/* Vendor raw servant coefficient images (0x6000..0x77f4). */
	if (p_raw_servant) {
		for (i = 0; i < RUBENS_RAW_SERVANT_TBL_NUM; i++) {
			const struct rubens_yuv_main_block *e =
				&rubens_raw_servant_tbl[i];

			if (!mtk_cq_append(&b, raw_base + e->off, e->vals,
					   e->cnt))
				goto fail;
		}
		dev_dbg(dev->dev, "RUBENS-RAW servant replay: %zu blocks\n",
			 (size_t)RUBENS_RAW_SERVANT_TBL_NUM);
	}

	/* Override the curated raw values with the photo/image-scenario values
	 * (non-DMA blocks only; DMA base entries are handled by our own stats
	 * and IMGO sections). Appended after the curated replay so it wins. */
	if (p_raw_full) {
		unsigned int n = 0;

		for (i = 0; i < RUBENS_RAW_FULL_TBL_NUM; i++) {
			const struct rubens_yuv_main_block *e =
				&rubens_raw_full_tbl[i];

			if (e->cnt >= 2 && e->vals[1] == 3)
				continue;	/* DMA base, handled below */
			/* TG blocks carry the 4640x3472 photo geometry; keep
			 * the curated 1920x1080 TG instead. */
			if (e->off >= 0x0700 && e->off < 0x0800)
				continue;
			if (!mtk_cq_append(&b, raw_base + e->off, e->vals,
					   e->cnt))
				goto fail;
			n++;
		}
		dev_dbg(dev->dev, "RUBENS-RAW full-value override: %u blocks\n", n);
	}

	/* IMGO raw image output (vendor config_imgo_branch). */
	if (p_imgo) {
		u32 im[10];
		u32 pak = (u32)p_imgo_pak_val;

		rubens_fill_imgo_regs(im, w, h, f->fmt.pix_mp.pixelformat,
				    main_buf->daddr);
		if (!mtk_cq_append(&b, raw_base + REG_IMGO_R1_BASE, im,
				   p_imgo_split ? 4 : (p_imgo_tail ? 10 : 8)))
			goto fail;
		if (p_imgo_pak &&
		    !mtk_cq_append(&b, raw_base + 0x0cc0, &pak, 1))
			goto fail;
		/* Extra vendor image-path blocks our curated table omitted:
		 * 0x0c00 CRP_R3 window, 0x0c40 UFE_R1 (values from the MIUI
		 * photo capture, isp/vendor-raw-main-photo2.txt).  The crop
		 * window words are vendor-resolution literals, so rebuild them
		 * for the streaming format (p_crp_mode). */
		if (p_imgo) {
			u32 crp3[4] = {
				0x00100d90, 0x121f0000, 0xffff0000, 0x00000010 };
			u32 ufe[3] = { 0x090f0000, 0x0d8f0000, 0x00000000 };
			u32 pmrg2[4] = { 0x00100000 | (h & 0xffff),
					 ((w - 1) & 0xffff) << 16,
					 0xffff0000, (h / 4) & 0xffff };
			u32 pmrg3[4] = { 0x00100000 | ((h / 2) & 0xffff),
					 ((w - 1) & 0xffff) << 16,
					 0xffff0000, (h / 4) & 0xffff };

			/* Vendor order: PMRG -> CRP -> MOD5 IMGO.  The vendor CQ
			 * carries PMRG_R2/R3 as four-word blocks: word0 =
			 * 0x00100000|vsize, word1 = (hsize-1)<<16, word2 =
			 * 0xffff0000, word3 = vsize/4 (measured on the vendor
			 * YUV capture: 1920x1436 -> 0x0010059c/(0x77f<<16)/
			 * 0xffff0000/0x164, half-res block -> 0x001002ce). */
			if (p_pmrg_mode) {
				if (!mtk_cq_append(&b, raw_base + 0x2940, pmrg2, 4))
					goto fail;
				if (!mtk_cq_append(&b, raw_base + 0x2980, pmrg3, 4))
					goto fail;
			}
			if (p_crp_mode == 1) {
				crp3[0] = 0x00100000 | (h & 0xffff);
				crp3[1] = ((w - 1) & 0xffff) << 16;
			}
			if (p_crp_mode != 2 &&
			    !mtk_cq_append(&b, raw_base + 0x0c00, crp3, 4))
				goto fail;
			/* UFE crop in beat units (see p_ufe_mode): word0 =
			 * (w/ppc - 1) << 16, word1 = (h - 1) << 16.
			 * mode 1 = vendor convention (ppc 2 -> 2319 for 4640),
			 * mode 3 = stream convention (ppc 4 -> 479 for 1920). */
			if (p_ufe_mode == 1) {
				ufe[0] = (((w / 2) - 1) & 0xffff) << 16;
				ufe[1] = ((h - 1) & 0xffff) << 16;
			} else if (p_ufe_mode == 3) {
				ufe[0] = (((w / 4) - 1) & 0xffff) << 16;
				ufe[1] = ((h - 1) & 0xffff) << 16;
			}
			if (p_ufe_mode != 2 &&
			    !mtk_cq_append(&b, raw_base + 0x0c40, ufe, 3))
				goto fail;
			dev_dbg(dev->dev,
				 "RUBENS-CRP mode=%d crp3=%08x/%08x/%08x/%08x pmrg=%d %08x/%08x %08x/%08x ufe=%d %08x/%08x/%08x\n",
				 p_crp_mode, crp3[0], crp3[1], crp3[2], crp3[3],
				 p_pmrg_mode, pmrg2[0], pmrg2[1], pmrg3[0], pmrg3[1],
				 p_ufe_mode, ufe[0], ufe[1], ufe[2]);

			/* K50: the ORIDMA block above only reaches the outer
			 * (composed) page.  Measured on MT6895: after the CQ
			 * runs, the inner page latches CTL_EN/MOD5/MOD6/MISC
			 * from the CQ but keeps IMGO base/size at 0 and CRP at
			 * its reset default 0x0001ffff/0xffff0000 - i.e. the
			 * pixel sink is never configured where the engine reads
			 * it.  Mirror the block into the inner page exactly the
			 * way the vendor's TG force-start already does for
			 * TG_SEN_MODE/TG_VF_CON.
			 */
			if (p_imgo_inner) {
				void __iomem *ib = dev->base_inner;

				for (i = 0; i < (p_imgo_tail ? 10 : 8); i++)
					writel_relaxed(im[i],
						       ib + REG_IMGO_R1_BASE + i * 4);
				writel_relaxed(pak, ib + 0x0cc0);
				if (p_crp_mode != 2) {
					writel_relaxed(crp3[0], ib + 0x0c00);
					writel_relaxed(crp3[1], ib + 0x0c04);
					writel_relaxed(crp3[2], ib + 0x0c08);
					writel_relaxed(crp3[3], ib + 0x0c0c);
				}
				if (p_pmrg_mode) {
					writel_relaxed(pmrg2[0], ib + 0x2940);
					writel_relaxed(pmrg2[1], ib + 0x2944);
					writel_relaxed(pmrg3[0], ib + 0x2980);
					writel_relaxed(pmrg3[1], ib + 0x2984);
				}
				writel_relaxed(p_imgo_ctl_en |
					       (p_pmrg_mode == 1 ? 0x4000 : 0),
					       ib + REG_CTL_EN);
				writel_relaxed((u32)p_mod5, ib + REG_CTL_MOD5_EN);
				writel_relaxed((u32)p_mod6, ib + REG_CTL_MOD6_EN);
				writel_relaxed(p_misc ? (u32)p_misc : 0x80014,
					       ib + REG_CTL_MISC);
				dev_dbg(dev->dev,
					 "RUBENS-IMGO-INNER wrote base=%08x/%08x sz=%08x/%08x/%08x crp=%08x/%08x ctl_en=%08x\n",
					 im[0], im[1], im[4], im[5], im[6],
					 crp3[0], crp3[1],
					 p_imgo_ctl_en |
					 (p_pmrg_mode == 1 ? 0x4000 : 0));
			}

			/* CQ-ordered DB load: CTL_MISC sits at the head of the
			 * table, so a load forced there would only latch the
			 * previous frame's values.  Re-issue it with the force
			 * bit at the TAIL of the pixel config. */
			if (p_misc & CTL_DB_LOAD_FORCE) {
				u32 misc_force = (u32)p_misc;

				if (!mtk_cq_append(&b, raw_base + 0x060,
						   &misc_force, 1))
					goto fail;
				dev_dbg(dev->dev,
					 "RUBENS-DBLOAD tail misc=0x%08x\n",
					 misc_force);
			}
		}

		dev_dbg(dev->dev,
			 "RUBENS-IMGO MAIN base=0x%llx %ux%u fmt=0x%x xsize=%u ysize=%u stride=%u ctl_en=0x%x pak=0x%x words=%d con0=%08x\n",
			 (u64)main_buf->daddr, w, h,
			 f->fmt.pix_mp.pixelformat, im[4], im[5], im[6],
			 p_imgo_ctl_en | (p_pmrg_mode == 1 ? 0x4000 : 0), pak,
			 p_imgo_tail ? 10 : 8, im[8]);
	}

	/* CAM_YUV output DMA bases (probe): give every YUV ORIDMAO output a
	 * scratch base so the vendor YUV head can be enabled without faults.
	 */
	if (p_yuv) {
		u32 yuvb = raw_base + 0x20000;

		if (!rubens_yuv_va) {
			size_t ysz = SZ_32M;

			/* Large enough to contain a full-frame YUV write from
			 * any channel in case the modules ignore the ORIDMA
			 * XSIZE/YSIZE we set. */
			while (ysz >= SZ_16M) {
				rubens_yuv_va = dma_alloc_coherent(dev->dev, ysz,
								 &rubens_yuv_dma,
								 GFP_KERNEL);
				if (rubens_yuv_va)
					break;
				ysz >>= 1;
			}
			if (!rubens_yuv_va) {
				dev_dbg(dev->dev, "RUBENS-YUV alloc failed\n");
				goto fail;
			}
			memset(rubens_yuv_va, 0, ysz);
			dev_dbg(dev->dev, "RUBENS-YUV alloc %zu bytes\n", ysz);
		}
		if (p_yuv_clr)
			memset(rubens_yuv_va, 0, SZ_64K);

		if (p_yuv_pat && main_buf) {
			/* diagnostic only: proves vb2_plane_vaddr() is the buffer
			 * that reaches the client file */
			void *dst = vb2_plane_vaddr(&main_buf->vbb.vb2_buf, 0);
			size_t sz = vb2_plane_size(&main_buf->vbb.vb2_buf, 0);

			if (dst && sz) {
				if (sz > SZ_32M)
					sz = SZ_32M;
				memset(dst, 0x5a, sz);
				dev_dbg(dev->dev,
					 "RUBENS-YUV pattern: -> vbuf %zu bytes (dst=%px)\n",
					 sz, dst);
			}
		}
		/* Full vendor CAM_YUV page-5 MAIN configuration, replayed from
		 * the MIUI-camera capture where the HAL actually drives the YUV
		 * outputs (74 blocks vs the 18 of the earlier stats-only
		 * scenario). Entries whose second word is 3 are 36-bit DMA
		 * base+msb pairs (YUVO_R1, YUVBO_R1, YUVO_R2/R3, RZH1N2TO,
		 * DRZS4NO, ACTSO, ...); each output gets its own 1 MB window in
		 * our buffer. The modules MOD5 enables are all configured here,
		 * unlike the earlier partial replay. See isp/cam-yuv-plan.md 7g.
		 */
		{
			unsigned int slot = 0;
			dma_addr_t ybase = rubens_yuv_dma;

			if (p_yuv_vb2 && main_buf)
				ybase = main_buf->daddr;

			for (i = 0; i < RUBENS_YUV_MAIN_TBL_NUM; i++) {
				const struct rubens_yuv_main_block *e =
					&rubens_yuv_main_tbl[i];
				u32 tmp[16];

				if (e->cnt >= 2 && e->vals[1] == 3 &&
				    e->cnt <= ARRAY_SIZE(tmp)) {
					dma_addr_t a;

					if (p_yuv_planar && p_yuv_vb2 &&
					    main_buf) {
						u64 ysz = (u64)rubens_yuv_ufbc_line(w,
							  (u32)p_yuv_bpp) * h;
						u64 uvsz = ysz / 4;

						if (slot == 0)
							a = main_buf->daddr;
						else if (slot == 1)
							a = main_buf->daddr + ysz;
						else if (slot == 2)
							a = main_buf->daddr + ysz + uvsz;
						else
							a = rubens_yuv_dma +
							    (dma_addr_t)(slot - 3) * SZ_1M;
					} else {
						a = ybase +
						    (dma_addr_t)slot * SZ_1M;
					}
					slot++;
					memcpy(tmp, e->vals,
					       e->cnt * sizeof(u32));
					tmp[0] = (u32)a;
					tmp[1] = (u32)((u64)a >> 32);
					if (!mtk_cq_append(&b, yuvb + e->off,
							   tmp, e->cnt))
						goto fail;
					continue;
				}
				/* NOTE: rewriting ONLY the 0x059c0780
				 * (1436x1920) geometry word in these scaler
				 * blocks BREAKS frame completion - the scaler
				 * blocks carry their own ratio/step words, so
				 * patching only the size desynchronises them.
				 * p_yuv_geom rewrites the whole size-dependent
				 * family instead (rubens_yuv_geom_fix()).
				 */
				if (p_yuv_geom && e->cnt <= ARRAY_SIZE(tmp)) {
					memcpy(tmp, e->vals,
					       e->cnt * sizeof(u32));
					if (rubens_yuv_geom_fix(tmp, e->off, w, h,
							      p_yuv_geom)) {
						if (!mtk_cq_append(&b,
								   yuvb + e->off,
								   tmp, e->cnt))
							goto fail;
						continue;
					}
				}
				if (!mtk_cq_append(&b, yuvb + e->off, e->vals,
						   e->cnt))
					goto fail;
			}
			dev_dbg(dev->dev,
				 "RUBENS-YUV MAIN page5 replay: %zu blocks, %u DMA out, base=0x%llx\n",
				 (size_t)RUBENS_YUV_MAIN_TBL_NUM, slot,
				 (u64)rubens_yuv_dma);
		}

		if (p_yuv_fixsize) {
			u32 sz[3];
			/* XSIZE/STRIDE are byte counts; the bit stream aligns the
			 * width to 64 px, so use the UFBC line size. */
			u32 ystride = rubens_yuv_ufbc_line(w, (u32)p_yuv_bpp);
			u32 uvstride = w / 2;

			sz[0] = ystride - 1;
			sz[1] = h - 1;
			sz[2] = ystride;
			if (!mtk_cq_append(&b, yuvb + 0x4200 + 0x10, sz, 3))
				goto fail;
			sz[0] = uvstride - 1;
			sz[1] = h / 2 - 1;
			sz[2] = uvstride;
			if (!mtk_cq_append(&b, yuvb + 0x42b0 + 0x10, sz, 3))
				goto fail;
			if (!mtk_cq_append(&b, yuvb + 0x4360 + 0x10, sz, 3))
				goto fail;
			if (p_yuv_con) {
				u32 con[2];
				int blk;

				con[0] = p_yuv_con0;
				con[1] = p_yuv_con1;
				for (blk = 0; blk < 3; blk++) {
					u32 bo = blk == 0 ? 0x4200 :
						 blk == 1 ? 0x42b0 : 0x4360;

					if (!mtk_cq_append(&b,
							   yuvb + bo + 0x20,
							   con, 2))
						goto fail;
				}
				dev_dbg(dev->dev,
					 "RUBENS-YUV con: CON0=0x%x CON1=0x%x on 3 ORIDMA\n",
					 p_yuv_con0, p_yuv_con1);
			}
			dev_dbg(dev->dev,
				 "RUBENS-YUV fixsize: Y %ux%u str%u, UV %ux%u str%u\n",
				 ystride, h, ystride, uvstride, h / 2, uvstride);
		}

		/*
		 * NOTE: forcing the YUV ORIDMA format CON registers (words 7/8/9)
		 * to 0 was tried and is DANGEROUS - it does not merely fail to
		 * stream, it stalls the camera DMA hard enough to take the display
		 * down with it (panthor FW ping timeout -> MCU stop failure ->
		 * "AS_ACTIVE bit stuck, device unusable").  Do not re-add it.
		 * The CON values must be derived from the format, not zeroed.
		 */
	}

	/* Interrupt enables (same layout as the _ST status bits): VS(0),
	 * SOF(8), TG_VS_ORG(11), HW_PASS1_DONE(20), SW_PASS1_DONE(22),
	 * DCIF SOF(25). The vendor table writes these via CQ on every frame.
	 */
	val[0] = p_inten_val ? (u32)p_inten_val :
		 (VS_INT_ST | SOF_INT_ST | TG_VS_INT_ORG_ST |
		  HW_PASS1_DON_ST | SW_PASS1_DON_ST | DCIF_SOF_INT_EN |
		  DCIF_SUB_SOF_INT_EN);   /* 0x100 RAW_INT_EN */
	val[1] = 0;                     /* 0x104 */
	val[2] = 0;                     /* 0x108 */
	val[3] = 0;                     /* 0x10c */
	val[4] = (u32)p_int2_en;        /* 0x110 INT2_EN: honor the knob */
	if (!mtk_cq_append(&b, raw_base + REG_CTL_RAW_INT_EN, val, 5))
		goto fail;

	/* K50 Round 89: vendor-only hidden register block 0x60..0xA8.
	 * Captured from the HyperOS live stream via kprobe (see §124):
	 * our block reads 0 for 0x64/0x70/0x74/0x78/0x84/0xA0 while the
	 * vendor's block holds non-zero values there, and none of these
	 * offsets has a symbol in any vendor mtk_cam-regs.h nor appears in
	 * any captured CQ table.  p_hidden=1 replays them verbatim.
	 */
	if (p_hidden) {
		u32 hv[19] = {
			0x00080014, 0x02026000, 0x00000000, 0x00000000,
			0xf8000100, 0x15028155, 0x00000001, 0x00000000,
			0x00000000, 0x00000081, 0x00000000, 0x00000000,
			0x00010000, 0x00000000, 0x00000000, 0x00000000,
			0x00000401, 0x00000000, 0x00000000,
		};
		if (!mtk_cq_append(&b, raw_base + 0x0060, hv, 19))
			goto fail;
		dev_dbg(dev->dev, "RUBENS-HIDDEN block 0x60..0xA8 appended\n");
	}

	/* Statistics DMA outputs. The vendor sets MOD5_EN=0x7ff and
	 * MOD6_EN=0x08 in the SCQ table (bit3 = ULC, the stats DMA engine);
	 * the CAMCTL head above writes the same values. Point every ULC
	 * channel at our own zeroed coherent buffer so none of them can
	 * fault, and keep LSCI/AAI inputs on zeroed scratch too.
	 */
	if (!rubens_stats_va) {
		rubens_stats_va = dma_alloc_coherent(dev->dev, RUBENS_STATS_SIZE,
						   &rubens_stats_dma, GFP_KERNEL);
		if (!rubens_stats_va) {
			dev_dbg(dev->dev, "RUBENS-KCQ stats alloc failed\n");
			goto fail;
		}
		memset(rubens_stats_va, p_ulc_fill ? (u8)p_ulc_fill : 0,
		       RUBENS_STATS_SIZE);
		if (p_ulc_fill)
			dev_dbg(dev->dev,
				 "RUBENS-ULCFILL byte=%02x size=%d\n",
				 p_ulc_fill & 0xff, (int)RUBENS_STATS_SIZE);
		if (p_stats_dump) {
			rubens_stats_dumps = 0;
			INIT_DELAYED_WORK(&rubens_stats_dwork,
					  rubens_stats_dump_work);
			schedule_delayed_work(&rubens_stats_dwork,
					      msecs_to_jiffies(1000));
		}
	}

	stats_lo = (u32)(rubens_stats_dma & 0xffffffff);
	stats_hi = (u32)((rubens_stats_dma >> 32) & 0xf);

	/* ULC DMA base/msb pairs (vendor wrote {base, msb, 0, 0}); the size
	 * blocks (0x49f0, 0x4b50, ...) come from rubens_kcq_tbl unchanged.
	 */
	st[0] = stats_lo; st[1] = stats_hi; st[2] = 0; st[3] = 0;
	st[4] = 0; st[5] = 0; st[6] = 0;
#define RUBENS_STAT_BASE(_reg, _off)					\
	do {								\
		st[0] = stats_lo + (_off);				\
		if (!mtk_cq_append(&b, raw_base + (_reg), st, 4))	\
			goto fail;					\
	} while (0)
	RUBENS_STAT_BASE(0x4b40, RUBENS_ST_TNCSBO);
	RUBENS_STAT_BASE(0x49e0, RUBENS_ST_AAHO);
	RUBENS_STAT_BASE(0x4bf0, RUBENS_ST_AFO);
	RUBENS_STAT_BASE(0x4ca0, RUBENS_ST_TSFSO1);
	RUBENS_STAT_BASE(0x4de0, RUBENS_ST_TSFSO2);
	RUBENS_STAT_BASE(0x4d20, RUBENS_ST_FLKO);
	RUBENS_STAT_BASE(0x4ce0, RUBENS_ST_LTMSO);
	if (p_stat_ufe)
		RUBENS_STAT_BASE(0x4d60, RUBENS_ST_UFEO);
#undef RUBENS_STAT_BASE

	dev_dbg(dev->dev, "RUBENS-STATS ufe=%d ufeo=0x%08x\n",
		 p_stat_ufe, p_stat_ufe ? (stats_lo + RUBENS_ST_UFEO) : 0);

	/* LTMSO size block (vendor values lived in another buffer). */
	st[0] = 0x3ff; st[1] = 0x2f; st[2] = 0x400; st[3] = 0;
	if (!mtk_cq_append(&b, raw_base + 0x4cf0, st, 4))
		goto fail;

	/* LSCI (LSC input) + AAI, zeroed scratch, mirroring the vendor
	 * LSCI descriptor layout (base, msb, 0, 0, 0x7ff, 0xf, 0x800).
	 */
	st[0] = stats_lo + RUBENS_ST_LSCI; st[1] = stats_hi;
	st[2] = 0; st[3] = 0; st[4] = 0x7ff; st[5] = 0xf; st[6] = 0x800;
	if (!mtk_cq_append(&b, raw_base + REG_LSCI_R1_BASE, st, 7))
		goto fail;
	if (!mtk_cq_append(&b, raw_base + REG_AAI_R1_BASE, st, 7))
		goto fail;

	/* FHO (frame handshaker) — vendor config_fho_with_info, present
	 * in EVERY vendor table. The FHO fetches a per-frame 0x40-byte
	 * info entry via the CQI_R2 port; with the pointer left at 0 the
	 * fetch faults on iova 0 and the CQ execution stage (gated on the
	 * frame handshake) never runs — CQ_DONE fires but no descriptor
	 * write lands. Point the info pointer at a zeroed scratch block
	 * inside the mapped work buffer.
	 */
	{
		u32 fho[13];
		dma_addr_t scratch_iova;

		if (!rubens_fho_va) {
			rubens_fho_va = dma_alloc_coherent(dev->dev, 0x100,
							 &rubens_fho_dma, GFP_KERNEL);
			if (!rubens_fho_va) {
				dev_dbg(dev->dev, "RUBENS-KCQ fho alloc failed\n");
				goto fail;
			}
			memset(rubens_fho_va, 0, 0x100);
		}
		scratch_iova = rubens_fho_dma;

		memset(fho, 0, sizeof(fho));
		if (p_fho_cq) {
			fho[0] = 0x10;          /* 0x4968: unnamed register */
			if (!mtk_cq_append(&b, raw_base + 0x4968, fho, 1))
				goto fail;
			fho[0] = scratch_iova & 0xffffffff;
			fho[1] = scratch_iova >> 32;
			if (!mtk_cq_append(&b, raw_base + 0x4980, fho, 2))
				goto fail;
		}
		/* 0x4994 = REG_FRAME_SEQ_NUM. The vendor's table starts the
		 * hardware frame index at 1; leaving it 0 keeps
		 * irq_info.frame_idx_inner == 0, so the raw state machine
		 * never matches a request and never reloads the CQ.
		 */
		if (p_fseq_write) {
			fho[0] = rubens_fseq_val(s_data);
			fho[1] = 0;
			if (!mtk_cq_append(&b, raw_base + 0x4994, fho, 12))
				goto fail;
		}
	}

	/* Exact vendor page-3 MAIN table replay (p_vendor_cq). */
	if (p_vendor_cq) {
		u32 fs[12];
		u32 sub[2];

		if (!rubens_fho_va) {
			rubens_fho_va = dma_alloc_coherent(dev->dev, 0x100,
							   &rubens_fho_dma, GFP_KERNEL);
			if (!rubens_fho_va)
				goto fail;
			memset(rubens_fho_va, 0, 0x100);
		}
		/* External-table mode must never silently fall back to inline
		 * coefficient tables: that made a supposed A/B experiment invalid.
		 * rubens_ext_tbl_init() is done from raw subdev s_stream(1).
		 */
		if (p_ext_table && !rubens_ext_tbl_va) {
			dev_info(dev->dev, "K50-EXTTBL missing before compose\n");
			goto fail;
		}
		for (i = 0; i < RUBENS_VCQ_NUM; i++) {
			const struct rubens_yuv_main_block *e = &rubens_vcq_tbl[i];

			/* K50: entries 66-72 are SUB-type regs; skip in MAIN when isolating */
			if (p_main_isolate && i >= 66)
				continue;
			if (e->off == 0x4980) {
				sub[0] = (u32)rubens_fho_dma;
				sub[1] = (u32)((u64)rubens_fho_dma >> 32);
				if (!mtk_cq_append(&b, raw_base + 0x4980, sub, 2))
					goto fail;
				continue;
			}
			/* K50: EXTERNAL-TABLE for coefficient tables (vendor parity) */
			if (p_ext_table && rubens_ext_tbl_va &&
			    (e->off == 0x6000 || e->off == 0x67fc ||
			     e->off == 0x6ff8 || e->off == 0x77f4)) {
				dma_addr_t ext_iova = rubens_ext_tbl_dma;
				int ext_cnt = e->cnt;

				if (e->off == 0x67fc)
					ext_iova += 511 * 4;
				else if (e->off == 0x6ff8)
					ext_iova += 1022 * 4;
				else if (e->off == 0x77f4)
					ext_iova += 1533 * 4;

				if (!mtk_cq_append_ext(&b, raw_base + e->off,
						       ext_iova, ext_cnt))
					goto fail;
				continue;
			}
			if (!mtk_cq_append(&b, raw_base + e->off, e->vals, e->cnt))
				goto fail;
		}
		/* FHO handshake pointer: never leave it at 0 (iova-0 fault).
		 * K50: skip when isolating MAIN/SUB (these are SUB-type regs). */
		if (!p_main_isolate) {
			sub[0] = (u32)rubens_fho_dma;
			sub[1] = (u32)((u64)rubens_fho_dma >> 32);
			if (!mtk_cq_append(&b, raw_base + 0x4980, sub, 2))
				goto fail;
			memset(fs, 0, sizeof(fs));
			fs[0] = rubens_fseq_val(s_data);
			if (!mtk_cq_append(&b, raw_base + 0x4994, fs, 12))
				goto fail;
		}
		dev_dbg(dev->dev, "RUBENS-VCQ replay: %zu blocks\n",
			 (size_t)RUBENS_VCQ_NUM);
	}

	if (p_ccm) {
		static const u32 ccm[9] = {
			0x1ef80338, 0x00001fd0, 0x02f21f6b, 0x00001fa3,
			0x1ea20009, 0x00000355, 0x00000049, 0x0fdf0020,
			0x1ce729ce
		};

		/* The vendor dumps label these 0x51000/0x52000 relative to the
		 * PAGE 5 (YUV) base, which is raw_base + 0x20000.  Writing them
		 * into the RAW page (raw_base + 0x51000) overshot the register
		 * file and produced a green-cast frame. */
		if (!mtk_cq_append(&b, raw_base + 0x20000 + 0x1000, ccm, 9))
			goto fail;
		if (!mtk_cq_append(&b, raw_base + 0x20000 + 0x2000, ccm, 9))
			goto fail;
	}

	/* K50 M2M: give the RAWI_R2 input engine a source.  Layout matches the
	 * other CAM DMA blocks (0x00 base, 0x04 msb, 0x10 xsize, 0x14 ysize,
	 * 0x18 stride, 0x20 con0).  The rawi-2 queue is 16-bit per sample, so
	 * one line is w*2 bytes and XSIZE is bytes-per-line minus one, the same
	 * convention the vendor table uses for IMGO (4999 for 4000 px RAW10).
	 */
	if (p_rawi_dma && mtk_cam_feature_is_m2m(dev->pipeline->feature_active)) {
		struct mtk_cam_request *rq = mtk_cam_s_data_get_req(s_data);
		u32 rd[10];
		dma_addr_t in = s_data->frame_params.img_ins[0].buf[0].iova;
		u32 isz = s_data->frame_params.img_ins[0].buf[0].size;
		u32 stride = ALIGN(w * 2, 16);
		int pi, si;

		/* The capture stream data carries no input image: the rawi-2
		 * buffer is queued on the OUTPUT node, which is its own stream
		 * data of the same request.  Take the first one that has a
		 * populated image input.
		 */
		if (!in && rq) {
			for (pi = 0; pi <= MTKCAM_SUBDEV_MAX && !in; pi++) {
				for (si = 0; si < mtk_cam_req_get_num_s_data(rq, pi); si++) {
					struct mtk_cam_request_stream_data *sd =
						mtk_cam_req_get_s_data(rq, pi, si);

					if (!sd)
						continue;
					if (sd->frame_params.img_ins[0].buf[0].iova) {
						in = sd->frame_params.img_ins[0].buf[0].iova;
						isz = sd->frame_params.img_ins[0].buf[0].size;
						break;
					}
				}
			}
		}

		/* Last resort: the address recorded when the rawi-2 buffer was
		 * queued (the output node has its own stream data).
		 */
		if (!in) {
			in = rubens_rawi_iova;
			isz = rubens_rawi_size;
		}

		memset(rd, 0, sizeof(rd));
		rd[0] = (u32)in;
		rd[1] = (u32)(in >> 32);
		rd[4] = stride - 1;	/* XSIZE: bytes per line - 1 */
		rd[5] = h - 1;		/* YSIZE */
		rd[6] = stride;		/* STRIDE */
		rd[8] = (u32)p_rawi_con0;	/* CON0 */

		if (!mtk_cq_append(&b, raw_base + REG_RAWI_R2_BASE, rd,
				   p_rawi_tail ? 10 : 8))
			goto fail;
		dev_dbg(dev->dev,
			 "RUBENS-RAWI2 dma iova=0x%llx size=%u xsize=%u ysize=%u stride=%u con0=%08x\n",
			 (u64)in, isz, rd[4], rd[5], rd[6], rd[8]);
	}

	if (rubens_p_dedup_cq >= 2) {
		struct mtk_cq_desc *d0 = (struct mtk_cq_desc *)buf_entry->buffer.va;
		struct mtk_cq_desc *nend;
		int dropped = rubens_cq_dedup_last(d0, b.desc, &nend);

		dev_dbg(dev->dev, "RUBENS-DEDUP2 dropped=%d desc %d->%d\n",
			 dropped, (int)(b.desc - d0), (int)(nend - d0));
		b.desc = nend;
	}

	if (p_cq_dump) {
		struct mtk_cq_desc *d0 = (struct mtk_cq_desc *)buf_entry->buffer.va;
		struct mtk_cq_desc *d;
		int idx = 0;

		dev_dbg(dev->dev, "RUBENS-CQDUMP n=%d bytes=%zu\n",
			 (int)(b.desc - d0),
			 (size_t)((u8 *)b.desc - (u8 *)d0) +
			 (size_t)((u8 *)b.values_end - (u8 *)b.values));
		for (d = d0; d < b.desc; d++) {
			u32 off = (d->ctrl & 0xffff) |
				  (((d->ctrl >> MTK_CQ_DESC_ADDR_H_S) & 0x1f) << 16);
			u32 cnt = ((d->ctrl & MTK_CQ_DESC_COUNT_MASK) >>
				   MTK_CQ_DESC_COUNT_S) + 1;

			dev_dbg(dev->dev, "RUBENS-CQD %d off=0x%05x cnt=%u\n",
				 idx++, off, cnt);
		}
	}

	if (rubens_p_dedup_cq) {
		dev_dbg(dev->dev, "RUBENS-DEDUP skipped=%lu main_desc=%d\n",
			 rubens_dedup_skip,
			 (int)(b.desc - (struct mtk_cq_desc *)
			       buf_entry->buffer.va));
		rubens_dedup_skip = 0;
	}

	/* End-of-table marker for the initial (MAIN) table */
	/* K50: emit vendor page5 (CAM_YUV) descriptors from HyperOS dump.
	 * 74 descriptors, 1255 words.  Gated by p_page5_vendor (default 0).
	 * These configure the CAM_YUV pipeline at raw_base + 0x20000.
	 */
	if (p_page5_vendor) {
		unsigned int p5_count = 0;
		for (i = 0; i < RUBENS_PAGE5_DESC_COUNT; i++) {
			u32 p5_addr = raw_base + 0x20000 +
				     rubens_page5_descs[i].reg;
			if (!mtk_cq_append(&b, p5_addr,
					   rubens_page5_descs[i].vals,
					   rubens_page5_descs[i].cnt))
				goto fail;
			p5_count++;
		}
		dev_info(dev->dev,
			 "RUBENS-PAGE5 emitted %u descs\n", p5_count);
	}

	/* K50 (12-07): the YUV window table (vendor p5 0x3780, 54 words).  It must
	 * be in the MAIN table for the window/geometry modules to reach RDY
	 * (bit18-19), but adding it to the static table broke the main path, so it
	 * is emitted here behind a parameter. */
	if (p_yuv_win_main) {
		u32 ctl[54];
		int i;

		for (i = 0; i < 27; i++) {
			ctl[i * 2] = 0x8a00;
			ctl[i * 2 + 1] = 0;
		}
		if (!mtk_cq_append(&b, raw_base + 0x20000 + 0x3780,
				   ctl, 54))
			goto fail;
	}

	/* K50: vendor YUV page-5 0x100 block (19 words, first word 0x4). */
	if (p_yuv_0100) {
		static const u32 y100[19] = {
			0x00000004, 0x00000000, 0x00000000, 0x00000000,
			0x00000000, 0x00000000, 0x00000000, 0x00000000,
			0x00000000, 0x00000000, 0x00000000, 0x00000000,
			0x00000000, 0x00000000, 0x00000000, 0x00000000,
			0x00000000, 0x00000000, 0x00000000, 0x00000000
		};

		if (!mtk_cq_append(&b, raw_base + 0x20000 + 0x100,
				   y100, 19))
			goto fail;
	}

	mtk_cq_desc_end(&b);

	/* SUB table: the registers the hardware SCQ re-fetches every frame
	 * (vendor SUB2). Reproduce the vendor table (fully decoded from the
	 * Android apply trace) instead of a minimal hand-built one — the
	 * raw's frame handshake and pass1-done come from these per-frame
	 * writes, and without them the hardware never issues CQ_DONE/
	 * FRAME_DONE and the statistics DMAs stay idle.
	 *
	 * The table also configures the paired CAM_YUV block (page 5,
	 * raw_base + 0x20000) because the raw pipeline's output stage lives
	 * there.
	 */
	{
		struct mtk_cq_builder sub = b;

		sub.is_sub = 1;
		u32 ctl[54];
		u32 yuv_base = raw_base + 0x20000;
		unsigned int main_size, sub_size, sub_off;

		main_size = (u8 *)b.desc - (u8 *)buf_entry->buffer.va;
		sub_off = ALIGN(main_size, 8);
		sub.desc = (struct mtk_cq_desc *)((u8 *)buf_entry->buffer.va +
						  sub_off);
		sub.desc_start = sub.desc;
		sub.desc_iova = buf_entry->buffer.iova + sub_off;
		/* sub.values already continues below the MAIN value area */

		/* FHO per-frame handshake. The info pointer must be a mapped
		 * buffer — the per-frame SUB2 fetch faulted when it targeted
		 * work-buffer + 0x8000 (the CQ work buffer maps 0x8000).
		 */
		memset(ctl, 0, sizeof(ctl));
		if (p_fho_cq) {
			ctl[0] = 0x10;
			if (!mtk_cq_append(&sub, raw_base + 0x4968, ctl, 1))
				goto fail;
			ctl[0] = (u32)(rubens_fho_dma & 0xffffffff);
			ctl[1] = (u32)(rubens_fho_dma >> 32);
			if (!mtk_cq_append(&sub, raw_base + 0x4980, ctl, 2))
				goto fail;
		}
		memset(ctl, 0, sizeof(ctl));
		if (p_fseq_write) {
			ctl[0] = rubens_fseq_val(s_data);
			if (!mtk_cq_append(&sub, raw_base + 0x4994, ctl, 12))
				goto fail;
		}

		/* Raw interrupt enable block (vendor 0x030100, 27 words). */
		memset(ctl, 0, sizeof(ctl));
		ctl[0] = 0x044fffc1;
		ctl[4] = 0x100;
		if (!mtk_cq_append(&sub, raw_base + 0x100, ctl, 27))
			goto fail;

		/* YUV interrupt enable block (vendor 0x050100, 19 words). */
		if (p_sub_yuv) {
			memset(ctl, 0, sizeof(ctl));
			ctl[0] = (u32)p_yuv_inten;
			if (!mtk_cq_append(&sub, yuv_base + 0x100, ctl, 19))
				goto fail;
		}

		/* Window/stride tables (vendor 0x032c00 and 0x053780). */
		{
			int i;

			for (i = 0; i < 11; i++) {
				ctl[i * 2] = 0x8a00;
				ctl[i * 2 + 1] = 0;
			}
			if (!mtk_cq_append(&sub, raw_base + 0x2c00, ctl, 22))
				goto fail;
			if (p_sub_yuv && p_yuv_win) {
				for (i = 0; i < 27; i++) {
					ctl[i * 2] = 0x8a00;
					ctl[i * 2 + 1] = 0;
				}
				if (!mtk_cq_append(&sub, yuv_base + 0x3780,
						   ctl, 54))
					goto fail;
			}
		}

		memset(ctl, 0, sizeof(ctl));
		ctl[0] = (u32)p_fbc_rcnt;
		if (p_fbc_inc >= 2 &&
		    !mtk_cq_append(&sub, raw_base + 0x0a4, ctl, 1))
			goto fail;
		if (p_sub_yuv) {
			ctl[0] = 0x3ccf2;	/* MIUI-camera capture value */
			if (!mtk_cq_append(&sub, yuv_base + 0x0a4, ctl, 1))
				goto fail;
		}

		memset(ctl, 0, sizeof(ctl));
		if (p_swpass1 >= 0) {
			ctl[0] = (u32)p_swpass1;
			if (!mtk_cq_append(&sub, raw_base + 0x0c8, ctl, 2))
				goto fail;
		}
		if (!mtk_cq_append(&sub, raw_base + 0x040, ctl, 6))
			goto fail;
		if (p_sub_yuv &&
		    !mtk_cq_append(&sub, yuv_base + 0x040, ctl, 5))
			goto fail;

		/* 0x000 CTL_EN: with a PMRG block present the vendor also sets
		 * bit14 (0x4000) in the same CQ, so keep them together. */
		ctl[0] = p_ctl_en_raw ? p_ctl_en_raw :
			(p_imgo ?
			(p_imgo_ctl_en | (p_pmrg_mode == 1 ? 0x4000 : 0)) :
			p_ctl_en);
		ctl[1] = p_en2;         /* 0x004 EN2 */
		ctl[2] = (u32)p_head2;   /* 0x008 */
		ctl[3] = 0;             /* 0x00c */
		ctl[4] = p_mod5;        /* 0x010 MOD5_EN */
		ctl[5] = p_mod6;        /* 0x014 MOD6_EN */
		if (!mtk_cq_append(&sub, raw_base + 0x000, ctl, 6))
			goto fail;

		if (p_sub_yuv && p_yuv_dcmd) {
			memset(ctl, 0, sizeof(ctl));
			ctl[0] = (u32)p_yuv_dcmd;
			if (!mtk_cq_append(&sub, yuv_base + 0x310, ctl, 1))
				goto fail;
			if (!mtk_cq_append(&sub, yuv_base + 0x314, ctl, 1))
				goto fail;
		}

		/* K50: CQI fetch-engine bases for the CAM_YUV bank. */
		if (p_cqi_yuv) {
			static const u32 cqi_off[4] = {
				REG_CQI_R1_BASE, REG_CQI_R2_BASE,
				REG_CQI_R3_BASE, REG_CQI_R4_BASE
			};
			u32 cb[2];
			unsigned int ci;

			cb[0] = (u32)(rubens_stats_dma & 0xffffffff);
			cb[1] = (u32)((u64)rubens_stats_dma >> 32);
			for (ci = 0; ci < 4; ci++) {
				if (!mtk_cq_append(&b, yuv_base + cqi_off[ci],
						   cb, 2))
					goto fail;
			}
		}

		if (p_sub_yuv && p_yuv_ctlen) {
			/* Values from the MIUI-camera capture (SUB desc 13):
			 * CTL_EN=1, EN2=0x7f, 0x8=0x1e77f, 0xc=0x7e05bcf,
			 * MOD5=0x7ffffff (reads back 0xffffff, 24-bit).
			 */
			ctl[0] = 1; ctl[1] = (u32)p_yuv_en2; ctl[2] = 0x1e77f;
			ctl[3] = 0x7e05bcf; ctl[4] = (u32)p_yuv_mod5;
			if (!mtk_cq_append(&sub, yuv_base + 0x000, ctl, 5))
				goto fail;
		}

		/* MISC blocks (vendor 0x030060 / 0x050060). */
		memset(ctl, 0, sizeof(ctl));
		ctl[0] = 0x00080014; ctl[1] = p_misc_vendor ? 0x02026000 : 0x02120000;
		ctl[4] = p_misc_vendor ? 0xf8000100 : 0xf8000102; ctl[5] = 0x15028155; ctl[6] = 1;
		ctl[9] = p_misc_vendor ? 0x00000081 : 0;
		ctl[12] = 0x00010000; ctl[16] = p_misc_vendor ? 0x00000401 : 0x00000400;
		if (!mtk_cq_append(&sub, raw_base + 0x060, ctl, 17))
			goto fail;
		if (p_sub_yuv && p_yuv_misc) {
			/* SUB desc 15: {0,0x1030,0,0,0,0x1055,0x234323,...} */
			memset(ctl, 0, sizeof(ctl));
			ctl[1] = 0x1030;
			ctl[5] = 0x1055;
			ctl[6] = 0x234323;
			if (!mtk_cq_append(&sub, yuv_base + 0x060, ctl, 17))
				goto fail;
		}
		ctl[0] = 0x00080004;
		if (!mtk_cq_append(&sub, raw_base + 0x060, ctl, 1))
			goto fail;
		ctl[0] = 0x00080014;
		if (!mtk_cq_append(&sub, raw_base + 0x060, ctl, 1))
			goto fail;

		/* CQ SUB1 tail (vendor zeroes it every frame). */
		memset(ctl, 0, sizeof(ctl));
		if (!mtk_cq_append(&sub, raw_base + 0x6c4, ctl, 2))
			goto fail;
		if (!mtk_cq_append(&sub, raw_base + 0x6d4, ctl, 1))
			goto fail;

		/* Per-frame IMGO output re-arm (same base/size table). */
		if (p_imgo && p_imgo_sub) {
			u32 im[10];
			u32 pak = (u32)p_imgo_pak_val;

			rubens_fill_imgo_regs(im, w, h, f->fmt.pix_mp.pixelformat,
					    main_buf->daddr);
			if (!mtk_cq_append(&sub, raw_base + REG_IMGO_R1_BASE,
					   im, p_imgo_tail ? 10 : 8))
				goto fail;
			if (p_imgo_pak &&
			    !mtk_cq_append(&sub, raw_base + 0x0cc0, &pak, 1))
				goto fail;
		}

		mtk_cq_desc_end(&sub);
		sub_size = (u8 *)sub.desc - (u8 *)((u8 *)buf_entry->buffer.va +
						   sub_off);

		buf_entry->cq_desc_offset = 0;
		buf_entry->cq_desc_size = main_size;
		buf_entry->sub_cq_desc_offset = sub_off;
		buf_entry->sub_cq_desc_size = sub_size;
		desc_size = main_size;

		if (p_cqdump) {
			struct mtk_cq_desc *md = (struct mtk_cq_desc *)buf_entry->buffer.va;
			struct mtk_cq_desc *sd;
			u8 *cva = (u8 *)buf_entry->buffer.va;
			u32 i, n;

			n = main_size / sizeof(*md);
			for (i = 0; i < n; i++) {
				u32 ctrl = md[i].ctrl, reg, cnt, *v = NULL;

				if ((ctrl & MTK_CQ_DESC_TYPE_MASK) == MTK_CQ_DESC_TYPE_END)
					continue;
				reg = (ctrl & 0xffff) | (((ctrl >> 27) & 0x1f) << 16);
				cnt = ((ctrl >> 16) & 0x1ff) + 1;
				if (md[i].values_iova >= buf_entry->buffer.iova &&
				    md[i].values_iova < buf_entry->buffer.iova + buf_entry->buffer.size)
					v = (u32 *)(cva + (md[i].values_iova - buf_entry->buffer.iova));
				dev_dbg(dev->dev,
					 "RUBENS-KCQCQ M[%d] reg=%05x cnt=%u v=%08x %08x %08x %08x\n",
					 i, reg, cnt, v ? v[0] : 0, (v && cnt > 1) ? v[1] : 0,
					 (v && cnt > 2) ? v[2] : 0, (v && cnt > 3) ? v[3] : 0);
			}
			sd = (struct mtk_cq_desc *)(cva + sub_off);
			n = sub_size / sizeof(*sd);
			for (i = 0; i < n; i++) {
				u32 ctrl = sd[i].ctrl, reg, cnt, *v = NULL;

				if ((ctrl & MTK_CQ_DESC_TYPE_MASK) == MTK_CQ_DESC_TYPE_END)
					continue;
				reg = (ctrl & 0xffff) | (((ctrl >> 27) & 0x1f) << 16);
				cnt = ((ctrl >> 16) & 0x1ff) + 1;
				if (sd[i].values_iova >= buf_entry->buffer.iova &&
				    sd[i].values_iova < buf_entry->buffer.iova + buf_entry->buffer.size)
					v = (u32 *)(cva + (sd[i].values_iova - buf_entry->buffer.iova));
				dev_dbg(dev->dev,
					 "RUBENS-KCQCQ S[%d] reg=%05x cnt=%u v=%08x %08x %08x %08x\n",
					 i, reg, cnt, v ? v[0] : 0, (v && cnt > 1) ? v[1] : 0,
					 (v && cnt > 2) ? v[2] : 0, (v && cnt > 3) ? v[3] : 0);
			}
		}
	}

	dev_dbg(dev->dev,
		 "RUBENS-KCQ compose: imgo=0x%llx aao=0x%llx %dx%d desc_size=%d descs=%ld\n",
		 (u64)main_buf->daddr, (u64)buf_entry->meta_buffer.iova,
			 w, h, desc_size,
			 (b.desc - (struct mtk_cq_desc *)buf_entry->buffer.va));

	/* These hexdumps cover the whole CQ value area. With the CAM_YUV
	 * page-5 replay that is thousands of words; printing it on every
	 * stream-on floods a slow fbcon/serial console and the redraw stalls
	 * the whole system (CMDQ IRQ_LONG, camera ctx watchdog). Gate it.
	 */
	if (p_regdump) {
		print_hex_dump(KERN_INFO, "RUBENS-KCQ table ",
			       DUMP_PREFIX_OFFSET, 16, 4,
			       buf_entry->buffer.va,
			       min_t(unsigned int, desc_size + 16, 96), false);
		{
			unsigned int vbytes =
				(u8 *)buf_entry->buffer.va + buf_entry->buffer.size -
				(u8 *)b.values;

			print_hex_dump(KERN_INFO, "RUBENS-KCQ values ",
				       DUMP_PREFIX_OFFSET, 16, 4,
				       b.values, min_t(unsigned int, vbytes, 0x800),
				       false);
		}
	}

	{
		/* Walk every descriptor, print ctrl+values_iova, and dump the
		 * 11 CAMCTL head words for whichever descriptor targets the
		 * CAMCTL block (ctrl low bits == 0x000).
		 */
		struct mtk_cq_desc *d = (struct mtk_cq_desc *)buf_entry->buffer.va;
		long i, nd = b.desc - d;

		if (p_regdump) {
			for (i = 0; i < nd; i++) {
				u32 r = d[i].ctrl & 0xffff;
				u64 off;

				dev_dbg(dev->dev,
					 "RUBENS-CQD[%02ld] ctrl=%08x reg=%04x iova=%llx\n",
					 i, d[i].ctrl, r,
					 (u64)d[i].values_iova);
				if (r != 0x0000)
					continue;
				off = (u64)d[i].values_iova -
				      (u64)buf_entry->buffer.iova;
				if (off + 0x2c > buf_entry->buffer.size)
					continue;
				print_hex_dump(KERN_INFO, "RUBENS-CQHEAD ",
					       DUMP_PREFIX_OFFSET, 16, 4,
					       (u8 *)buf_entry->buffer.va + off,
					       0x2c, false);
			}
		}
	}

	rubens_compose_seq++;
	return desc_size;

fail:
	dev_dbg(dev->dev, "RUBENS-KCQ compose: value/desc area collision\n");
	return 0;
}


/*
 * RUBENS hybrid: with libccd as the composer (p_kcq=0) the image path works but
 * libccd only programs the statistics DMAs when its tuning blob enables them,
 * and even then it cannot configure the windows (that config lives in
 * libccd-internal structs fed from the frame parameters).
 *
 * The kernel composer, by contrast, demonstrably produces real non-zero AAHO
 * statistics because it points every ULC statistics DMA at its own coherent
 * buffer with the sizes from the curated rubens_kcq_tbl.  So in CCD mode we arm
 * exactly those DMA registers ourselves, from the same curated values, and let
 * libccd keep composing the image path.  libccd's CQ does not contain the
 * statistics descriptors when its blob is zeroed, so these writes survive.
 */
/*
 * Allocation half.  dma_alloc_coherent() may not be called from atomic
 * context, so this runs from apply_cq() (process context) - calling it from the
 * CQ-done IRQ was a bug: it hit "kernel BUG at mm/vmalloc.c" via
 * dma_common_pages_remap -> __get_vm_area_node.
 */
void rubens_stats_setup(struct mtk_raw_device *dev)
{
	if (rubens_stats_va)
		return;
	rubens_stats_va = dma_alloc_coherent(dev->dev, RUBENS_STATS_SIZE,
					   &rubens_stats_dma, GFP_KERNEL);
	if (!rubens_stats_va) {
		dev_info(dev->dev, "RUBENS-ARM stats alloc failed\n");
		return;
	}
	memset(rubens_stats_va, 0, RUBENS_STATS_SIZE);
	if (p_stats_dump) {
		rubens_stats_dumps = 0;
		INIT_DELAYED_WORK(&rubens_stats_dwork, rubens_stats_dump_work);
		schedule_delayed_work(&rubens_stats_dwork, msecs_to_jiffies(1000));
	}
}

/* Register half.  IRQ-safe: no allocation, only writel_relaxed. */
void rubens_stats_arm(struct mtk_raw_device *dev)
{
	u32 lo, hi;
	int i;

	if (!p_arm)
		return;
	if (!rubens_stats_va)
		return;

	lo = (u32)(rubens_stats_dma & 0xffffffff);
	hi = (u32)((rubens_stats_dma >> 32) & 0xf);

	/*
	 * Replay the WHOLE curated table, exactly as mtk_cam_compose_raw_cq()
	 * applies it, not just the statistics DMA size blocks.
	 *
	 * The earlier 0x4900..0x4f00 filter was wrong: the AA/AF WINDOW
	 * configuration (entries at 0x2480, 0x272c, 0x2a3c, 0x2a80, 0x2ac4,
	 * 0x2b00, 0x2b40, 0x2b80, 0x2e00 and the 0x0100 block) lives outside
	 * that range, and on the CCD path libccd fills those registers from the
	 * tuning blob - which is zeroed.  Without them the statistics DMAs have
	 * no windows and write nothing, which is why enabling the ULC engine
	 * alone (MOD6_EN bit 3, patched by the harness hook) produced zeros.
	 */
	for (i = 0; i < ARRAY_SIZE(rubens_kcq_tbl); i++) {
		u32 off = rubens_kcq_tbl[i].off;
		u32 j;

		if (p_armstat && off < 0x2000)
			continue;
		for (j = 0; j < rubens_kcq_tbl[i].cnt; j++)
			writel_relaxed(rubens_kcq_vals[rubens_kcq_tbl[i].idx + j],
				       dev->base + off + j * 4);
	}

	/* LTMSO size (the composer writes this programmatically) */
	writel_relaxed(0x3ff, dev->base + 0x4cf0);
	writel_relaxed(0x2f,  dev->base + 0x4cf4);
	writel_relaxed(0x400, dev->base + 0x4cf8);
	writel_relaxed(0,     dev->base + 0x4cfc);

	/* ULC DMA bases -> regions inside our own buffer */
#define RUBENS_ARM_BASE(_reg, _off)					\
	do {								\
		writel_relaxed(lo + (_off), dev->base + (_reg));	\
		writel_relaxed(hi, dev->base + (_reg) + 4);		\
	} while (0)
	RUBENS_ARM_BASE(0x4b40, RUBENS_ST_TNCSBO);
	RUBENS_ARM_BASE(0x49e0, RUBENS_ST_AAHO);
	RUBENS_ARM_BASE(0x4bf0, RUBENS_ST_AFO);
	RUBENS_ARM_BASE(0x4ca0, RUBENS_ST_TSFSO1);
	RUBENS_ARM_BASE(0x4de0, RUBENS_ST_TSFSO2);
	RUBENS_ARM_BASE(0x4d20, RUBENS_ST_FLKO);
	RUBENS_ARM_BASE(0x4ce0, RUBENS_ST_LTMSO);
#undef RUBENS_ARM_BASE

	/*
	 * MOD6_EN is left alone by default: ORing 0x08 in at CQ-done was tried
	 * and stops frame completion.  p_arm_mod6 opts in, for the stats-only
	 * arm (p_armstat=1 + p_arm=1) where the CAMCTL head stays exactly as
	 * libccd wrote it.
	 */
	if (p_arm_mod6) {
		u32 m = readl_relaxed(dev->base + REG_CTL_MOD6_EN);

		writel_relaxed(m | (u32)p_arm_mod6,
			       dev->base + REG_CTL_MOD6_EN);
	}

	dev_info(dev->dev, "RUBENS-ARM stats DMAs armed @0x%llx (p_kcq=%u)\n",
		 (u64)rubens_stats_dma, p_kcq);
}

/*
 * CCD mode: libccd composes the image path into buf_entry->buffer.va - the same
 * work buffer the kernel composer uses - and returns its descriptor extent in
 * the ACK (buf_entry->cq_desc_offset/size).  Its table ends with a
 * MTK_CQ_DESC_TYPE_END descriptor, so to add anything we must overwrite that
 * terminator and append our own descriptors plus a fresh terminator.
 *
 * Only the CAMCTL head cannot be fixed up after the fact (section 13j); anything
 * living in the table itself executes safely.  So the statistics setup the
 * kernel composer already knows how to emit is appended here, while libccd keeps
 * owning the image descriptors.
 */
#define RUBENS_ARM_RESERVE	0x4000	/* value area reserved for us */

void rubens_cq_append_stats(struct device *rawdev,
			  struct mtk_cam_working_buf_entry *buf_entry)
{
	struct mtk_cq_builder b;
	struct resource *res;
	u8 *va = (u8 *)buf_entry->buffer.va;
	u8 *base;
	dma_addr_t base_iova;
	u32 off, size, raw_base, lo, hi, v[4];
	int i, sub;

	/*
	 * Two CQ engines run per frame: the main one (REG_CQ_THR0_*) and the
	 * sub one (REG_CQ_SUB_THR0_*_2).  The sub engine executes after the
	 * main one, so a main-table append is shadowed by libccd's sub-table
	 * writes to the same registers (section 13j).  Default to the sub
	 * table; p_substats=0 restores the main-table behaviour.
	 */
	sub = p_substats && buf_entry->sub_cq_desc_size >
					  (int)sizeof(struct mtk_cq_desc);
	if (sub) {
		off = buf_entry->sub_cq_desc_offset;
		size = buf_entry->sub_cq_desc_size;
	} else {
		off = buf_entry->cq_desc_offset;
		size = buf_entry->cq_desc_size;
	}

	if (!size || size < (int)sizeof(struct mtk_cq_desc))
		return;

	/*
	 * Register addresses in CQ descriptors are ABSOLUTE physical
	 * addresses (see mtk_cam_compose_raw_cq).  The earlier version of
	 * this function appended the bare table offsets, so every descriptor
	 * it emitted targeted a register ~0x30000 too low and p_cqstats could
	 * never produce statistics, whatever the table contents were.
	 */
	res = platform_get_resource(to_platform_device(rawdev),
				    IORESOURCE_MEM, 0);
	if (!res) {
		dev_info(rawdev, "RUBENS-STATS append: no mem resource\n");
		return;
	}
	raw_base = (u32)res->start;

	if (!rubens_stats_va) {
		rubens_stats_va = dma_alloc_coherent(rawdev, RUBENS_STATS_SIZE,
						   &rubens_stats_dma, GFP_KERNEL);
		if (!rubens_stats_va)
			return;
		memset(rubens_stats_va, p_ulc_fill ? (u8)p_ulc_fill : 0,
		       RUBENS_STATS_SIZE);
	}

	lo = (u32)(rubens_stats_dma & 0xffffffff);
	hi = (u32)((rubens_stats_dma >> 32) & 0xf);

	base = va + off;
	base_iova = buf_entry->buffer.iova + off;

	/*
	 * Overwrite this table's REAL END descriptor with our first one.  The
	 * ACK's *_cq_desc_size is the allocation extent, which on real frames is
	 * longer than the used table (e.g. 156 reported / 6 descriptors used);
	 * appending at size-12 would land after the END - the CQ engine stops
	 * at the real END, so the descriptors would never execute and the write
	 * itself clobbers the neighbouring table's value area (0 frames).
	 */
	{
		u32 n = size / sizeof(struct mtk_cq_desc);
		struct mtk_cq_desc *d = (struct mtk_cq_desc *)base;

		for (i = 0; i < (int)n; i++)
			if (d[i].ctrl == MTK_CQ_DESC_TYPE_END)
				break;
		if (i >= (int)n)
			i = (int)n - 1;
		b.desc = &d[i];
		b.desc_iova = base_iova + i * sizeof(struct mtk_cq_desc);
	}

	b.values_end = (u32 *)(va + buf_entry->buffer.size -
			       RUBENS_ARM_RESERVE);
	b.values_end_iova = buf_entry->buffer.iova + buf_entry->buffer.size -
			    RUBENS_ARM_RESERVE;
	b.values = b.values_end;

	/*
	 * The WHOLE curated table, not just the 0x4900..0x4f00 statistics DMA
	 * blocks.  The AA/AF WINDOW configuration (0x2480, 0x272c, 0x2a3c,
	 * 0x2a80, 0x2ac4, 0x2b00, 0x2b40, 0x2b80, 0x2e00, 0x24c0, 0x25a0,
	 * ...) lives outside that range; without it the statistics DMAs have
	 * no windows and write nothing.
	 */
	for (i = 0; i < ARRAY_SIZE(rubens_kcq_tbl); i++) {
		if (rubens_kcq_tbl[i].off < (u32)p_append_lo)
			continue;
		if (!mtk_cq_append(&b, raw_base + rubens_kcq_tbl[i].off,
				   &rubens_kcq_vals[rubens_kcq_tbl[i].idx],
				   rubens_kcq_tbl[i].cnt))
			break;
	}

	/* LTMSO size (the composer writes this programmatically) */
	v[0] = 0x3ff; v[1] = 0x2f; v[2] = 0x400; v[3] = 0;
	mtk_cq_append(&b, raw_base + 0x4cf0, v, 4);

	/* ULC statistics DMA bases -> regions inside our own buffer */
	v[1] = hi;
	v[0] = lo + RUBENS_ST_TNCSBO;  mtk_cq_append(&b, raw_base + 0x4b40, v, 2);
	v[0] = lo + RUBENS_ST_AAHO;    mtk_cq_append(&b, raw_base + 0x49e0, v, 2);
	v[0] = lo + RUBENS_ST_AFO;     mtk_cq_append(&b, raw_base + 0x4bf0, v, 2);
	v[0] = lo + RUBENS_ST_TSFSO1;  mtk_cq_append(&b, raw_base + 0x4ca0, v, 2);
	v[0] = lo + RUBENS_ST_TSFSO2;  mtk_cq_append(&b, raw_base + 0x4de0, v, 2);
	v[0] = lo + RUBENS_ST_FLKO;    mtk_cq_append(&b, raw_base + 0x4d20, v, 2);
	v[0] = lo + RUBENS_ST_LTMSO;   mtk_cq_append(&b, raw_base + 0x4ce0, v, 2);

	/* enable the ULC engine (bit 3 of MOD6_EN) from inside the table */
	v[0] = p_mod6;
	mtk_cq_append(&b, raw_base + 0x014, v, 1);

	mtk_cq_desc_end(&b);

	i = (int)((u8 *)b.desc - base);
	if (sub)
		buf_entry->sub_cq_desc_size = i;
	else
		buf_entry->cq_desc_size = i;

	dev_info(rawdev,
		 "RUBENS-STATS %s append: %u -> %d bytes, raw_base=0x%x, stats=0x%llx\n",
		 sub ? "SUB" : "MAIN", size, i, raw_base, (u64)rubens_stats_dma);
}

static int p_camsys_halt;
static void rubens_apply_camsys_halt(struct mtk_raw_device *dev);

/* K50: TG stall sampler.  Reads TG/CSI2/P1 state from a workqueue so we never
 * touch the irq thread and never rely on /dev/mem (which returns garbage for
 * the 0x1a03_0000 window on some boots).  Write a count into
 * /sys/module/mtk_cam_isp/parameters/p_tgsample to start sampling NOW.
 */
static int p_tgsample;
static struct delayed_work rubens_tgs_work;
static struct mtk_raw_device *rubens_tgs_dev;
static int rubens_tgs_left;
static unsigned int rubens_tgs_n;
static bool rubens_tgs_inited;

/* forward decls for selfheal (defined later) */
static struct delayed_work rubens_selfheal_dwork;
static struct mtk_raw_device *rubens_she_rdev;
static bool rubens_she_inited;
extern atomic_t rubens_c_selfheal;
static void rubens_selfheal_work_fn(struct work_struct *work);

static void rubens_tgsample_work_fn(struct work_struct *w)
{
	struct mtk_raw_device *d = rubens_tgs_dev;
	static int nosof_ticks;
	static bool nosof_dumped;

	/* K50: d->cam (the camisp master) can be torn down before this work
	 * runs; reading d->cam->base then faults at +0xcc.  Bail out instead.
	 */
	if (!d || !d->base || !d->cam || !d->cam->base)
		return;
	pr_info("RUBENS-TGS %u vf=%08x px=%08x lin=%08x path=%08x fsz=%08x inter=%08x int=%08x m5=%08x fseq=%08x pkt=%08x ctl=%08x misc=%08x\n",
		rubens_tgs_n++,
		readl_relaxed(d->base + REG_TG_VF_CON),
		readl_relaxed(d->base + REG_TG_SEN_GRAB_PXL),
		readl_relaxed(d->base + REG_TG_SEN_GRAB_LIN),
		readl_relaxed(d->base + REG_TG_PATH_CFG),
		readl_relaxed(d->base + 0x0738),
		readl_relaxed(d->base + 0x073c),
		readl_relaxed(d->base + REG_CTL_RAW_INT_STAT),
		readl_relaxed(d->base + REG_CTL_RAW_MOD5_REQ_STAT),
		readl_relaxed(d->base + REG_FRAME_SEQ_NUM),
		readl_relaxed(d->base + REG_CTL_RAW_MOD6_REQ_STAT),
		readl_relaxed(d->base + REG_CTL_EN),
		readl_relaxed(d->base + REG_CTL_MISC));
	/* Round 28b: M1 取证 —— 起来这么久一个 SOF 都没有。 */
	if (p_stall_nosof > 0 && !nosof_dumped) {
		nosof_ticks++;
		if (!d->sof_count &&
		    nosof_ticks * 200 >= p_stall_nosof) {
			nosof_dumped = true;
			pr_info("RUBENS-STALL-NOSOF ticks=%d sof=0 (<- M1: TG never starts). CQ_EN=%08x/%08x SUBEN=%08x SUBCTL=%08x THR0CTL=%08x TG_VF=%08x TG_MODE=%08x GRAB_PXL=%08x GRAB_LIN=%08x FRMSIZE=%08x INTER=%08x PATH=%08x CTL_EN=%08x MISC=%08x INTen=%08x INTst=%08x M5en=%08x M5rq=%08x M5rd=%08x M6en=%08x M6rq=%08x M6rd=%08x\n",
				nosof_ticks,
				readl_relaxed(d->base + REG_CQ_EN),
				readl_relaxed(d->base_inner + REG_CQ_EN),
				readl_relaxed(d->base + REG_CQ_SUB_CQ_EN),
				readl_relaxed(d->base + REG_CQ_SUB_THR0_CTL),
				readl_relaxed(d->base + REG_CQ_THR0_CTL),
				readl_relaxed(d->base + REG_TG_VF_CON),
				readl_relaxed(d->base + REG_TG_SEN_MODE),
				readl_relaxed(d->base + REG_TG_SEN_GRAB_PXL),
				readl_relaxed(d->base + REG_TG_SEN_GRAB_LIN),
				readl_relaxed(d->base + 0x0738),
				readl_relaxed(d->base + 0x073c),
				readl_relaxed(d->base + REG_TG_PATH_CFG),
				readl_relaxed(d->base + REG_CTL_EN),
				readl_relaxed(d->base + REG_CTL_MISC),
				readl_relaxed(d->base + REG_CTL_RAW_INT_EN),
				readl_relaxed(d->base + REG_CTL_RAW_INT_STAT),
				readl_relaxed(d->base + REG_CTL_MOD5_EN),
				readl_relaxed(d->base + REG_CTL_RAW_MOD5_REQ_STAT),
				readl_relaxed(d->base + REG_CTL_RAW_MOD5_RDY_STAT),
				readl_relaxed(d->base + REG_CTL_MOD6_EN),
				readl_relaxed(d->base + REG_CTL_RAW_MOD6_REQ_STAT),
				readl_relaxed(d->base + REG_CTL_RAW_MOD6_RDY_STAT));
			/* K50 M1 selfheal: TG never started, try stream_off/on */
			if (p_selfheal > 0) {
				rubens_she_rdev = d;
				if (!rubens_she_inited) {
					INIT_DELAYED_WORK(&rubens_selfheal_dwork,
							  rubens_selfheal_work_fn);
					rubens_she_inited = true;
				}
				schedule_delayed_work(&rubens_selfheal_dwork,
						      msecs_to_jiffies(20));
				pr_info("K50-SELFHEAL-M1 scheduled (nosof=%dms)\n",
					p_stall_nosof);
			}
		}
	}
	if (--rubens_tgs_left > 0)
		schedule_delayed_work(&rubens_tgs_work, msecs_to_jiffies(200));
}

static void rubens_tgsample_start(struct mtk_raw_device *d, int n)
{
	if (!d || !d->base)
		return;
	if (!rubens_tgs_inited) {
		INIT_DELAYED_WORK(&rubens_tgs_work, rubens_tgsample_work_fn);
		rubens_tgs_inited = true;
	}
	rubens_tgs_dev = d;
	rubens_tgs_left = n;
	rubens_tgs_n = 0;
	schedule_delayed_work(&rubens_tgs_work, msecs_to_jiffies(20));
}

static int rubens_tgs_set(const char *val, const struct kernel_param *kp)
{
	int n = 0, ret;

	ret = kstrtoint(val, 0, &n);
	if (ret)
		return ret;
	p_tgsample = n;
	if (n > 0)
		rubens_tgsample_start(rubens_tgs_dev, n);
	return 0;
}

static const struct kernel_param_ops rubens_tgs_ops = {
	.set = rubens_tgs_set,
	.get = param_get_int,
};

module_param_cb(p_tgsample, &rubens_tgs_ops, &p_tgsample, 0644);
MODULE_PARM_DESC(p_tgsample,
		 "K50: write N to sample TG/CSI2/P1 state N times (200ms apart)");

void apply_cq(struct mtk_raw_device *dev,
	      int initial, dma_addr_t cq_addr,
	      unsigned int cq_size, unsigned int cq_offset,
	      unsigned int sub_cq_size, unsigned int sub_cq_offset)
{
	{
		static atomic_t _ac = ATOMIC_INIT(0);
		int _n = atomic_inc_return(&_ac);

		if (!(_n % 50))
			dev_info(dev->dev, "RUBENS-APPCQ n=%d initial=%d\n", _n, initial);
	}


	/* note: legacy CQ just trigger 1st frame */
	int trigger = USINGSCQ || initial;
	dma_addr_t main, sub;

	extern atomic_t rubens_c_apply;

	MTK_CAM_TRACE_FUNC_BEGIN(BASIC);
	atomic_inc(&rubens_c_apply);
	rubens_cq_iova = cq_addr + cq_offset;

	/* K50 timing probe */
	{
		extern int rubens_p_ts_probe;
		extern atomic_t rubens_ts_cnt;
		if (rubens_p_ts_probe && atomic_inc_return(&rubens_ts_cnt) < 400)
			pr_info("RUBENS-TS apply_cq t=%llu initial=%d cq=0x%llx sz=%u\n",
				(unsigned long long)ktime_get_boottime_ns(),
				initial, cq_addr, cq_size);
	}

	if (initial)
		dev_dbg(dev->dev,
			"apply 1st raw%d cq - addr:0x%llx ,size:%d/%d,offset:%d\n",
			dev->id, cq_addr, cq_size, sub_cq_size, sub_cq_offset);
	else
		dev_dbg(dev->dev,
			"apply raw%d cq - addr:0x%llx ,size:%d/%d,offset:%d\n",
			dev->id, cq_addr, cq_size, sub_cq_size, sub_cq_offset);

	rubens_cq_iova = cq_addr + cq_offset;
	rubens_cq_size = cq_size;

	/*
	 * RUBENS: out-of-band TG start for the libccd (p_kcq=0) path.
	 *
	 * The CQ table libccd composes writes VF_CON=0 and relies on the
	 * vendor's out-of-band mtk_cam_req_seninf_change() to raise
	 * CMOS_EN/TG_VFDATA_EN before the first apply.  This port cannot run
	 * that path (it needs struct media_link::android_vendor_data1, and
	 * mtk_cam_link_notify() rejects the pre-STREAMON seninf->raw link
	 * change outright), and the only other place that raises
	 * TG_VFDATA_EN lives inside `if (!ut_mode && p_kcq)` below.
	 *
	 * With p_kcq=0 the result is: the sensor streams, seninf forwards
	 * vsync, but the TG never starts a frame, so `sof count` stays 0 and
	 * mtk_ctx_watchdog fires.  Raise the bits directly here - the same
	 * registers the vendor sets, NOT a patch of libccd's composed CQ
	 * (that is what p_ccdvf did, and it collapsed the machine).
	 */
	/*
	 * K50 test40: re-assert CMOS_EN/VF_CON/GRAB/INT_EN on EVERY
	 * apply, not just the initial one.  test39's 2nd apply read
	 * RUBENS-TG raw tg=00000000/00000001/07800000/04380000, i.e.
	 * SEN_MODE.CMOS_EN cleared while GRAB landed: the CQ engine's
	 * per-frame replay of the TG block does not reliably write
	 * SEN_MODE, and without CMOS_EN the TG never grabs again
	 * (RAW REQ=0, RUBENS-YUVSTALL forever).  p_force_all=0 restores
	 * the previous initial-only behaviour.
	 */
	if (initial || p_force_all || p_tg_sen_keep) {
		u32 sen, vf;

		sen = readl_relaxed(dev->base + REG_TG_SEN_MODE);
		sen |= TG_SEN_MODE_CMOS_EN | TG_SEN_MODE_TIME_STP_EN;
		/* TG_DBL_DATA_BUS is a 2-bit field (vendor mtk_cam-mraw-regs.h:113
		 * "TG_DBL_DATA_BUS : 2", bits 4..5, mask 0x30), so a blind OR of
		 * BIT(4) would turn a p_tg_sen=0x06010021 (4ppc) into
		 * 0x06010031 (8ppc).  Take the field from p_tg_sen when set. */
		if (p_tg_sen)
			sen = (sen & ~0x30) | ((u32)p_tg_sen & 0x30);
		else
			sen |= TG_SEN_MODE_DBL_DATA_BUS;
		writel_relaxed(sen, dev->base + REG_TG_SEN_MODE);
		writel_relaxed(sen, dev->base_inner + REG_TG_SEN_MODE);
		vf = readl_relaxed(dev->base + REG_TG_VF_CON);
		if (p_vf_pre) {
			writel_relaxed(vf | TG_VFDATA_EN,
				       dev->base + REG_TG_VF_CON);
			writel_relaxed(vf | TG_VFDATA_EN,
				       dev->base_inner + REG_TG_VF_CON);
		}
		/* Round 19: record the intent for the p_page_dump diff. */
		rubens_tg_sen_wr = sen;
		rubens_tg_vf_wr = vf | TG_VFDATA_EN;

		dev_dbg(dev->dev,
			 "RUBENS-TGFORCE2 initial=%d sen=0x%x/0x%x vf=0x%x/0x%x\n",
			 initial,
			 readl_relaxed(dev->base + REG_TG_SEN_MODE),
			 readl_relaxed(dev->base_inner + REG_TG_SEN_MODE),
			 readl_relaxed(dev->base + REG_TG_VF_CON),
			 readl_relaxed(dev->base_inner + REG_TG_VF_CON));

		/* also the grab window + INT_EN, so a CQ replay of the
		 * vendor photo values cannot win.
		 */
		if (p_force_all) {
			u32 gw = p_tg_grab_w ? (u32)p_tg_grab_w :
				dev->pipeline->vdev_nodes
				[MTK_RAW_MAIN_STREAM_OUT -
				 MTK_RAW_SINK_NUM].active_fmt.fmt.pix_mp.width;
			u32 gh = p_tg_grab_h ? (u32)p_tg_grab_h :
				dev->pipeline->vdev_nodes
				[MTK_RAW_MAIN_STREAM_OUT -
				 MTK_RAW_SINK_NUM].active_fmt.fmt.pix_mp.height;
			u32 ien = VS_INT_ST | SOF_INT_ST |
				  TG_VS_INT_ORG_ST | HW_PASS1_DON_ST |
				  SW_PASS1_DON_ST | DCIF_SOF_INT_EN |
				  DCIF_SUB_SOF_INT_EN;

			writel_relaxed((gw << 16) | 0,
				       dev->base + REG_TG_SEN_GRAB_PXL);
			writel_relaxed((gh << 16) | 0,
				       dev->base + REG_TG_SEN_GRAB_LIN);
			writel_relaxed((gw << 16) | 0,
				       dev->base_inner +
				       REG_TG_SEN_GRAB_PXL);
			writel_relaxed((gh << 16) | 0,
				       dev->base_inner +
				       REG_TG_SEN_GRAB_LIN);

		if (p_force_inten) {
			writel_relaxed(ien, dev->base + REG_CTL_RAW_INT_EN);
			writel_relaxed(ien, dev->base_inner + REG_CTL_RAW_INT_EN);
		}

		/* K50: keep the module DCMs ungated during streaming.  reset()
		 * re-enables them (DCM_DIS=0) on its way out, and the watchdog
		 * dump shows MOD5_RDY_STAT bit0 (IMGO) never ready while bits
		 * 6..8 flap between runs - consistent with a module whose clock
		 * gate never wakes.  p_dcm=1 forces 0xfff/0x7ffff every apply. */
		if (p_dcm) {
			writel_relaxed(0xfff, dev->base +
				       REG_CTL_RAW_MOD5_DCM_DIS);
			writel_relaxed(0x7ffff, dev->base +
				       REG_CTL_RAW_MOD6_DCM_DIS);
			writel_relaxed(0xfff, dev->base_inner +
				       REG_CTL_RAW_MOD5_DCM_DIS);
			writel_relaxed(0x7ffff, dev->base_inner +
				       REG_CTL_RAW_MOD6_DCM_DIS);
			writel_relaxed(0xfff, dev->yuv_base +
				       REG_CTL_RAW_MOD5_DCM_DIS);
			dev_dbg(dev->dev,
				 "RUBENS-DCM mod5_dis=0x%x mod6_dis=0x%x\n",
				 readl_relaxed(dev->base +
					       REG_CTL_RAW_MOD5_DCM_DIS),
				 readl_relaxed(dev->base +
					       REG_CTL_RAW_MOD6_DCM_DIS));
		}

		dev_dbg(dev->dev,
			 "RUBENS-TGFORCE2b pxl=0x%x lin=0x%x (%ux%u) inten=0x%x\n",
			 (gw << 16) | 0, (gh << 16) | 0,
			 gw, gh,
			 readl_relaxed(dev->base + REG_CTL_RAW_INT_EN));
		}
	}

	/* K50 test53: out-of-band CQI_R2 base + FHO info pointer.
	 *
	 * The compose writes the FHO info pointer (0x4980) via the CQ, but
	 * the CQ execution stage is gated on the frame handshake (FHO),
	 * which fetches a 0x40-byte info entry via the CQI_R2 port. With
	 * the pointer left at 0 the fetch faults on iova 0, the CQ
	 * execution never runs, and "CQ_DONE fires but no descriptor write
	 * lands" (CTL_EN=0, IMGO base=0, INT_EN=0 -- every CQ write fails
	 * while out-of-band writel works). Write both out-of-band so the
	 * first trigger's FHO fetch succeeds.
	 */
	if (initial || p_force_all) {
		u32 flo, fhi;

		if (!rubens_fho_va) {
			rubens_fho_va = dma_alloc_coherent(dev->dev, 0x100,
							 &rubens_fho_dma, GFP_KERNEL);
			if (rubens_fho_va)
				memset(rubens_fho_va, 0, 0x100);
		}
		if (rubens_fho_dma) {
			flo = (u32)(rubens_fho_dma & 0xffffffff);
			fhi = (u32)(rubens_fho_dma >> 32);
			writel_relaxed(flo, dev->base + REG_CQI_R2_BASE);
			writel_relaxed(fhi, dev->base + REG_CQI_R2_BASE_MSB);
			writel_relaxed(flo, dev->base_inner + REG_CQI_R2_BASE);
			writel_relaxed(fhi, dev->base_inner + REG_CQI_R2_BASE_MSB);
			/* test62: 0x4980 is REG_RZH1N2TBO_R3_BASE, not an FHO
			 * info pointer; 0x4968 is unnamed in every header; and
			 * vendor never writes any of 0x4968/0x4980/0x4994.
			 * Keep all three behind p_fseq_write (default off). */
			if (p_fho_cq || p_fho_base == 2 ||
			    p_fho_base == 3) {
				writel_relaxed(flo, dev->base + 0x4980);
				writel_relaxed(fhi, dev->base + 0x4984);
				writel_relaxed(flo, dev->base_inner + 0x4980);
				writel_relaxed(fhi, dev->base_inner + 0x4984);
				writel_relaxed(0x10, dev->base + 0x4968);
				writel_relaxed(0x10, dev->base_inner + 0x4968);
			}
			if (p_fseq_write) {
				u32 fseq = rubens_fseq_val(NULL);

				writel_relaxed(fseq, dev->base + 0x4994);
				writel_relaxed(fseq, dev->base_inner + 0x4994);
				/* K50 (12-15): the vendor's per-frame table carries an
				 * incrementing 0x4994 - three consecutive HyperOS dumps
				 * read 1, 2 and 8 (cq_first_1/2/8, same 4000x3000 mode,
				 * YSIZE 0x0bb7).  Ours was frozen at 1 because the only
				 * increment sat at mtk_cam-raw.c:4518, beyond the
				 * "return desc_size" at :3024, i.e. in dead code.  Advance
				 * it once per CQ issue so the hardware counter moves the
				 * way the vendor's does. */
				if (p_fseq_write >= 2)
					rubens_compose_seq++;
			}
			if (p_fho_base) {
				writel_relaxed(flo, dev->base + REG_FHO_R1_BASE);
				writel_relaxed(fhi, dev->base + REG_FHO_R1_BASE + 4);
				writel_relaxed(flo, dev->base_inner + REG_FHO_R1_BASE);
				writel_relaxed(fhi,
					       dev->base_inner + REG_FHO_R1_BASE + 4);
				dev_dbg(dev->dev,
					 "RUBENS-FHOBASE o=0x%x/%x i=0x%x/%x\n",
					 readl_relaxed(dev->base + REG_FHO_R1_BASE),
					 readl_relaxed(dev->base + REG_FHO_R1_BASE + 4),
					 readl_relaxed(dev->base_inner + REG_FHO_R1_BASE),
					 readl_relaxed(
						dev->base_inner + REG_FHO_R1_BASE + 4));
			}
			dev_dbg(dev->dev,
				 "RUBENS-CQIOOB cqi_r2=0x%x/%x fho=0x%x/%x ctrl=0x%x seq=0x%x\n",
				 readl_relaxed(dev->base + REG_CQI_R2_BASE),
				 readl_relaxed(dev->base + REG_CQI_R2_BASE_MSB),
				 readl_relaxed(dev->base + 0x4980),
				 readl_relaxed(dev->base + 0x4984),
				 readl_relaxed(dev->base + 0x4968),
				 readl_relaxed(dev->base + 0x4994));
		}
	}

	/* K50 test61: give every CQI fetch engine an addressable base.
	 * Page34a shows CQI_R2 (bit16) and CQI_R4 (bit18) stuck REQ=1/RDY=0;
	 * with BASE=0 the fetch can never complete, and the CQ execution
	 * stage gates on those fetches.  R2 keeps its real FHO-info buffer
	 * from the test53 block above; R1/R3/R4 get the shared zero scratch. */
	if (p_cqi_base) {
		if (!rubens_cqi_va) {
			rubens_cqi_va = dma_alloc_coherent(dev->dev, 0x4000,
							  &rubens_cqi_dma,
							  GFP_KERNEL);
			if (rubens_cqi_va)
				memset(rubens_cqi_va, 0, 0x4000);
		}
		if (rubens_cqi_dma) {
			u32 clo = (u32)(rubens_cqi_dma & 0xffffffff);
			u32 chi = (u32)(rubens_cqi_dma >> 32);

			/* test64: with p_cqi_base >= 2 the CQI_R2 fetch engine
			 * also points at the 0x4000 zero scratch (the test53
			 * buffer is only 0x100, an over-long fetch would walk
			 * out of the mapping and never come back). */
			if (p_cqi_base >= 2) {
				writel_relaxed(clo,
					       dev->base + REG_CQI_R2_BASE);
				writel_relaxed(chi,
					       dev->base + REG_CQI_R2_BASE_MSB);
				writel_relaxed(clo,
					       dev->base_inner + REG_CQI_R2_BASE);
				writel_relaxed(chi,
					       dev->base_inner + REG_CQI_R2_BASE_MSB);
			}
			writel_relaxed(clo, dev->base + REG_CQI_R1_BASE);
			writel_relaxed(chi, dev->base + REG_CQI_R1_BASE_MSB);
			writel_relaxed(clo, dev->base + REG_CQI_R3_BASE);
			writel_relaxed(chi, dev->base + REG_CQI_R3_BASE_MSB);
			writel_relaxed(clo, dev->base + REG_CQI_R4_BASE);
			writel_relaxed(chi, dev->base + REG_CQI_R4_BASE_MSB);
			writel_relaxed(clo, dev->base_inner + REG_CQI_R1_BASE);
			writel_relaxed(chi, dev->base_inner + REG_CQI_R1_BASE_MSB);
			writel_relaxed(clo, dev->base_inner + REG_CQI_R3_BASE);
			writel_relaxed(chi, dev->base_inner + REG_CQI_R3_BASE_MSB);
			writel_relaxed(clo, dev->base_inner + REG_CQI_R4_BASE);
			writel_relaxed(chi, dev->base_inner + REG_CQI_R4_BASE_MSB);
			/* test64: this block used to slam REG_FRAME_SEQ_NUM
			 * back to 1 unconditionally, defeating p_fseq_write.
			 * Vendor never writes it, so keep it gated. */
			if (p_fseq_write) {
				u32 fseq = rubens_fseq_val(NULL);

				writel_relaxed(fseq, dev->base + 0x4994);
				writel_relaxed(fseq,
					       dev->base_inner + 0x4994);
			}
			dev_dbg(dev->dev,
				 "RUBENS-CQIBASE r1=%08x/%08x r3=%08x/%08x r4=%08x/%08x (scratch %pad)\n",
				 readl_relaxed(dev->base + REG_CQI_R1_BASE),
				 readl_relaxed(dev->base + REG_CQI_R1_BASE_MSB),
				 readl_relaxed(dev->base + REG_CQI_R3_BASE),
				 readl_relaxed(dev->base + REG_CQI_R3_BASE_MSB),
				 readl_relaxed(dev->base + REG_CQI_R4_BASE),
				 readl_relaxed(dev->base + REG_CQI_R4_BASE_MSB),
				 &rubens_cqi_dma);
		}
	}

	/* Round 23: see the p_vf_en declaration.  The SOF worker drops every
	 * FRAME_START while vf_en == 0, and no vendor path in this port ever
	 * sets it, so mtk_camsys_raw_frame_start() (composed buffer ->
	 * apply_cq -> qos) has never run on a steady-state frame.  Raise the
	 * flag here, out of band, without touching the composed CQ. */
	if (p_vf_en && atomic_read(&dev->vf_en) == 0) {
		atomic_set(&dev->vf_en, 1);
		dev_dbg(dev->dev, "RUBENS-VFEN apply: raw_dev->vf_en=1\n");
	}

	/*
	 * RUBENS: prove whether the TG-start path actually ran, and what the
	 * registers hold afterwards.  Without this there is no way to tell
	 * an apply_cq(initial=1) that never happened from one that ran but
	 * whose TG bits were clobbered before the first SOF.
	 */
	if (initial) {
		dev_dbg(dev->dev,
			 "RUBENS-TGSTART cq=0x%llx rd_sen=0x%x rd_vf=0x%x vf_en=%d fsz=%08x inter=%08x m5rq=%08x ctl=%08x\n",
			 (u64)cq_addr,
			 readl_relaxed(dev->base + REG_TG_SEN_MODE),
			 readl_relaxed(dev->base + REG_TG_VF_CON),
			 atomic_read(&dev->vf_en),
			 readl_relaxed(dev->base + 0x0738),
			 readl_relaxed(dev->base + 0x073c),
			 readl_relaxed(dev->base + REG_CTL_RAW_MOD5_REQ_STAT),
			 readl_relaxed(dev->base + REG_CTL_EN));
		/* K50: arm the TG sampler here - the apply_cq tail is not
		 * always reached and p_tgsample alone has no device pointer.
		 */
		rubens_tgs_dev = dev;
		rubens_tgsample_start(dev, 30);

		/* K50 2026-11-29: out-of-band FBC ring clear, before the CQ
		 * engine is armed.  The normal clear is a SUB-CQ descriptor
		 * (raw+0x2c00, 22 words of CTL1=0x8a00/CTL2=0); bad boots
		 * start with CNT=3/WCNT=0 and the engine never consumes the
		 * CQ that would clear it.  Write the same words directly.
		 */
		if (p_fbc_preclear) {
			int _fc, _fi;
			u32 _before = readl_relaxed(REG_FBC_CTL2(
				dev->base + FBC_R1A_BASE, 1));

			for (_fc = 0; _fc < 4; _fc++) {
				writel_relaxed(0x8a00, dev->base +
					       REG_FBC_CTL1(FBC_R1A_BASE, _fc));
				writel_relaxed(0, dev->base +
					       REG_FBC_CTL2(FBC_R1A_BASE, _fc));
			}
			wmb();
			_fi = (int)((readl_relaxed(REG_FBC_CTL2(
					dev->base + FBC_R1A_BASE, 1)) &
				     CNT_BIT_MASK) >> 16);
			dev_dbg(dev->dev,
				 "RUBENS-FBCPRECLEAR before=%08x cnt_after=%d\n",
				 _before, _fi);
		}
	}

	if (p_rearm) {
		writel_relaxed(0x7f9, dev->base + 0x00a4);
		writel_relaxed(0x7f9, dev->base_inner + 0x00a4);
		writel_relaxed(0x10, dev->base + 0x4968);
		writel_relaxed(0x10, dev->base_inner + 0x4968);
	}

	/* K50: FBC ring can re-enter CNT>0/WCNT=0 illegal state mid-stream;
	 * clear ONLY when illegal (conditional), not every apply_cq
	 * (unconditional clear resets the DMA write pointer). */
	if (p_fbc_reclear) {
		int _fc;
		for (_fc = 0; _fc < 4; _fc++) {
			u32 _ctl2 = readl_relaxed(dev->base +
				REG_FBC_CTL2(FBC_R1A_BASE, _fc));
			int _cnt = (_ctl2 & CNT_BIT_MASK) >> 16;
			int _wcnt = (_ctl2 & WCNT_BIT_MASK) >> 8;
			if (_cnt > 0 && _wcnt == 0) {
				writel_relaxed(0x8a00, dev->base +
					       REG_FBC_CTL1(FBC_R1A_BASE, _fc));
				writel_relaxed(0, dev->base +
					       REG_FBC_CTL2(FBC_R1A_BASE, _fc));
				wmb();
				dev_info_ratelimited(dev->dev,
					"K50-FBCFIX ch=%d cnt=%d wcnt=%d\n",
					_fc, _cnt, _wcnt);
			}
		}
	}

	if (!dev->pipeline->res_config.enable_hsf_raw) {
		main = cq_addr + cq_offset;
		sub = cq_addr + sub_cq_offset;
		if (p_thr0_override)
			main = (dma_addr_t)p_thr0_override;

		writel_relaxed(dmaaddr_lsb(main),
			       dev->base + REG_CQ_THR0_BASEADDR);
		writel_relaxed(dmaaddr_msb(main),
			       dev->base + REG_CQ_THR0_BASEADDR_MSB);
		writel_relaxed(cq_size,
			       dev->base + REG_CQ_THR0_DESC_SIZE);

		writel_relaxed(dmaaddr_lsb(sub),
			       dev->base + REG_CQ_SUB_THR0_BASEADDR_2);
		writel_relaxed(dmaaddr_msb(sub),
			       dev->base + REG_CQ_SUB_THR0_BASEADDR_MSB_2);
		writel_relaxed(sub_cq_size,
			       dev->base + REG_CQ_SUB_THR0_DESC_SIZE_2);

		/* Round 29: remember what we armed so the SOF worker can
		 * re-trigger the engine without a fresh composed buffer. */
		rubens_last_cq_main = main;
		rubens_last_cq_size = cq_size;

		if (p_ext_table) {
			struct mtk_cq_desc *d = (struct mtk_cq_desc *)
						(uintptr_t)rubens_cq_va;
			struct mtk_cq_desc *e = d + cq_size /
					     sizeof(struct mtk_cq_desc);
			unsigned int nd = 0, next = 0, ncoeff = 0;
			for (; d < e && (d->ctrl & MTK_CQ_DESC_TYPE_MASK) !=
			     MTK_CQ_DESC_TYPE_END; d++, nd++) {
				u32 off = d->ctrl & 0xffff;
				if (off == 0x6000 || off == 0x67fc ||
				    off == 0x6ff8 || off == 0x77f4) {
					ncoeff++;
					if (d->values_iova == rubens_ext_tbl_dma ||
					    d->values_iova == rubens_ext_tbl_dma + 511 * 4 ||
					    d->values_iova == rubens_ext_tbl_dma + 1022 * 4 ||
					    d->values_iova == rubens_ext_tbl_dma + 1533 * 4)
						next++;
				}
			}
			dev_info_ratelimited(dev->dev,
				"K50-EXTCQ main=%#llx size=%u descs=%u coeff=%u external=%u tbl=%#llx\n",
				(u64)main, cq_size, nd, ncoeff, next,
				(u64)rubens_ext_tbl_dma);
		}
		dev_dbg(dev->dev,
			 "RUBENS-CQ apply: main=0x%llx size=%u sub=0x%llx/%u offset=%u trigger=%d hsf=%d | RD base=0x%x size=%u\n",
			 (u64)main, cq_size, (u64)sub, sub_cq_size, sub_cq_offset,
			 trigger,
			 dev->pipeline->res_config.enable_hsf_raw,
			 readl_relaxed(dev->base + REG_CQ_THR0_BASEADDR),
			 readl_relaxed(dev->base + REG_CQ_THR0_DESC_SIZE));

		/* Vendor ground truth: SUB_THR0_1 stays 0 (unused). The
		 * SCQ engine runs off SUB_THR0_2, programmed above.
		 */

		/* RUBENS: point the CQI input bases at the composed CQ table
		 * *before* the first trigger.
		 *
		 * The CQ trigger kicks a DB-load fetch that reads through the
		 * CQI input engines.  With zero bases the first trigger faults
		 * on iova 0 and the engine latches stuck, so the composed table
		 * never runs and "[1st-CQD] all done" stays 0 - which in turn
		 * means mtk_cam_stream_on() is never reached and sof_count stays
		 * 0 even though vsyncs arrive.
		 *
		 * This used to be gated on p_kcq (the kernel-composer path).
		 * It is a property of the CQ engine, not of who composed the
		 * table, so run it for the libccd path too: it only tells the
		 * engine where libccd's table is, it does not compose it.
		 */
		/*
		 * RUBENS: this block must run for the libccd path too.  It was
		 * wrapped in `if (!ut_mode)` while ut_mode defaults to 1, so it
		 * never ran: the CQI input bases stayed 0, the first trigger
		 * faulted on iova 0, the CQ engine latched stuck, the composed
		 * table never executed and the RAW raised no SOF (only VS) --
		 * exactly "sof_count stays 0 even though vsyncs arrive".
		 */
		/* The CQ trigger also kicks the DB-load fetch, which reads
		 * through the CQI input engines. reset() leaves them
		 * enabled with zero bases: the first trigger faults on
		 * iova 0 and the engine latches stuck (later triggers are
		 * ignored). Point all CQI bases at the (mapped) table
		 * buffer before the first trigger.
		 */
		/*
		 * RUBENS: the CQI base ADDRESS writes that used to live here have
		 * been REMOVED to match downstream.
		 *
		 * Downstream's apply_cq() never writes REG_CQI_R*_BASE; it only
		 * calls set_fifo_threshold() on them (a FIFO threshold, not an
		 * address).  Downstream works, so the composed CQ (libccd / the
		 * MTK ISP HAL) must be the thing that sets the CQI bases.  This
		 * block was a port addition and writing it here duplicates (and
		 * can race) what the CQ already does.
		 */
	}

	/* K50 test40: original initial-only block, kept for A/B. */
	if (initial) {
		u32 sen, vf;

		sen = readl_relaxed(dev->base + REG_TG_SEN_MODE);
		sen |= TG_SEN_MODE_CMOS_EN | TG_SEN_MODE_TIME_STP_EN;
		/* TG_DBL_DATA_BUS is a 2-bit field (vendor mtk_cam-mraw-regs.h:113
		 * "TG_DBL_DATA_BUS : 2", bits 4..5, mask 0x30), so a blind OR of
		 * BIT(4) would turn a p_tg_sen=0x06010021 (4ppc) into
		 * 0x06010031 (8ppc).  Take the field from p_tg_sen when set. */
		if (p_tg_sen)
			sen = (sen & ~0x30) | ((u32)p_tg_sen & 0x30);
		else
			sen |= TG_SEN_MODE_DBL_DATA_BUS;
		writel_relaxed(sen, dev->base + REG_TG_SEN_MODE);
		writel_relaxed(sen, dev->base_inner + REG_TG_SEN_MODE);
		vf = readl_relaxed(dev->base + REG_TG_VF_CON);
		if (p_vf_pre) {
			writel_relaxed(vf | TG_VFDATA_EN,
				       dev->base + REG_TG_VF_CON);
			writel_relaxed(vf | TG_VFDATA_EN,
				       dev->base_inner + REG_TG_VF_CON);
		}
		/* Round 19: record the intent for the p_page_dump diff. */
		rubens_tg_sen_wr = sen;
		rubens_tg_vf_wr = vf | TG_VFDATA_EN;

		/* K50 test40: re-assert INT enables on every apply — test39
		 * left them from the initial write only, and the CQ table's
		 * INT block may clear them again. */
		if (p_force_all && p_force_inten) {
			u32 ien = VS_INT_ST | SOF_INT_ST |
				  TG_VS_INT_ORG_ST | HW_PASS1_DON_ST |
				  SW_PASS1_DON_ST | DCIF_SOF_INT_EN |
				  DCIF_SUB_SOF_INT_EN;

			writel_relaxed(ien, dev->base + REG_CTL_RAW_INT_EN);
			writel_relaxed(ien, dev->base_inner + REG_CTL_RAW_INT_EN);
		}

		/*
		 * K50 test39: the CQ table's INT block (0x100..0x168)
		 * is present in the composed table (verified: descriptor
		 * ctrl=0x18190100 targets raw_base+0x100 with 26 values
		 * whose first word is VS|SOF|HW_PASS1|SW_PASS1|DCIF_SOF)
		 * but test38 read REG_CTL_RAW_INT_EN back as 0 after
		 * "[1st-CQD] all done:1".  Either the CQ engine did not
		 * reach that descriptor, or the DB page it wrote is not
		 * the page we read.  Write the enable out-of-band so the
		 * TG's VS/SOF interrupts reach the CPU regardless.
		 */
		if (p_force_inten) {
			u32 ien = VS_INT_ST | SOF_INT_ST |
				  TG_VS_INT_ORG_ST | HW_PASS1_DON_ST |
				  SW_PASS1_DON_ST | DCIF_SOF_INT_EN |
				  DCIF_SUB_SOF_INT_EN;

			writel_relaxed(ien, dev->base + REG_CTL_RAW_INT_EN);
			writel_relaxed(ien, dev->base_inner + REG_CTL_RAW_INT_EN);
			writel_relaxed(1, dev->base + REG_CTL_RAW_INT6_EN);
			writel_relaxed(BIT(10), dev->base + REG_CTL_RAW_INT7_EN);
		}

		/*
		 * K50 test39: same problem for the TG grab window.
		 * test38 read GRAB_PXL/GRAB_LIN as 0xffff0000 (not the
		 * 0x07800000/0x04380000 our TGGRAB descriptor appends,
		 * nor the vendor 0x12200000/0x0d900000), so the CQ's TG
		 * block did not land either.  Force the window for the
		 * streaming format here; p_tg_grab_w/h still override.
		 */
		if (p_force_tg) {
			u32 gw = p_tg_grab_w ? (u32)p_tg_grab_w :
				dev->pipeline->vdev_nodes
				[MTK_RAW_MAIN_STREAM_OUT -
				 MTK_RAW_SINK_NUM].active_fmt.fmt.pix_mp.width;
			u32 gh = p_tg_grab_h ? (u32)p_tg_grab_h :
				dev->pipeline->vdev_nodes
				[MTK_RAW_MAIN_STREAM_OUT -
				 MTK_RAW_SINK_NUM].active_fmt.fmt.pix_mp.height;

			writel_relaxed((gw << 16) | 0,
				       dev->base + REG_TG_SEN_GRAB_PXL);
			writel_relaxed((gh << 16) | 0,
				       dev->base + REG_TG_SEN_GRAB_LIN);
			writel_relaxed((gw << 16) | 0,
				       dev->base_inner + REG_TG_SEN_GRAB_PXL);
			writel_relaxed((gh << 16) | 0,
				       dev->base_inner + REG_TG_SEN_GRAB_LIN);
			dev_dbg(dev->dev,
				 "RUBENS-TGFORCE pxl=0x%x lin=0x%x (%ux%u) rd=0x%x/0x%x\n",
				 (gw << 16) | 0, (gh << 16) | 0, gw, gh,
				 readl_relaxed(dev->base + REG_TG_SEN_GRAB_PXL),
				 readl_relaxed(dev->base + REG_TG_SEN_GRAB_LIN));
		}
	}

	/*
	 * K50 test40: LAST word on every apply.  Nothing below this
	 * block writes TG registers, so the out-of-band values
	 * survive until the CTL_CQ_THR0_START at the end of this
	 * function.
	 */
	if (p_force_all) {
		u32 sen = readl_relaxed(dev->base + REG_TG_SEN_MODE);
		u32 vf = readl_relaxed(dev->base + REG_TG_VF_CON);
		u32 gw = p_tg_grab_w ? (u32)p_tg_grab_w :
			dev->pipeline->vdev_nodes
			[MTK_RAW_MAIN_STREAM_OUT -
			 MTK_RAW_SINK_NUM].active_fmt.fmt.pix_mp.width;
		u32 gh = p_tg_grab_h ? (u32)p_tg_grab_h :
			dev->pipeline->vdev_nodes
			[MTK_RAW_MAIN_STREAM_OUT -
			 MTK_RAW_SINK_NUM].active_fmt.fmt.pix_mp.height;
		u32 ien = VS_INT_ST | SOF_INT_ST | TG_VS_INT_ORG_ST |
			  HW_PASS1_DON_ST | SW_PASS1_DON_ST |
			  DCIF_SOF_INT_EN | DCIF_SUB_SOF_INT_EN;

		sen |= TG_SEN_MODE_CMOS_EN | TG_SEN_MODE_TIME_STP_EN;
		/* TG_DBL_DATA_BUS is a 2-bit field (vendor mtk_cam-mraw-regs.h:113
		 * "TG_DBL_DATA_BUS : 2", bits 4..5, mask 0x30), so a blind OR of
		 * BIT(4) would turn a p_tg_sen=0x06010021 (4ppc) into
		 * 0x06010031 (8ppc).  Take the field from p_tg_sen when set. */
		if (p_tg_sen)
			sen = (sen & ~0x30) | ((u32)p_tg_sen & 0x30);
		else
			sen |= TG_SEN_MODE_DBL_DATA_BUS;
		writel_relaxed(sen, dev->base + REG_TG_SEN_MODE);
		writel_relaxed(sen, dev->base_inner + REG_TG_SEN_MODE);
		/*
		 * K50 Round 44 (p_vendson): the vendor turns VFDATA on inside
		 * stream_on(1); writing it here makes SOFs arrive before the
		 * first CQ-done, which is exactly what keeps initial_cq_done at
		 * 0 and the vendor sequence unreachable.
		 */
		{
			u32 vf_w = p_vendson ? vf : (vf | TG_VFDATA_EN);

			writel_relaxed(vf_w, dev->base + REG_TG_VF_CON);
			writel_relaxed(vf_w, dev->base_inner + REG_TG_VF_CON);
		}
		writel_relaxed((gw << 16) | 0,
			       dev->base + REG_TG_SEN_GRAB_PXL);
		writel_relaxed((gh << 16) | 0,
			       dev->base + REG_TG_SEN_GRAB_LIN);

		if (p_force_inten) {
			writel_relaxed(ien, dev->base +
				       REG_CTL_RAW_INT_EN);
			writel_relaxed(ien, dev->base_inner +
				       REG_CTL_RAW_INT_EN);
		}

		dev_dbg(dev->dev,
			 "RUBENS-TGLAST initial=%d sen=0x%x vf=0x%x pxl=0x%x lin=0x%x (%ux%u)\n",
			 initial,
			 readl_relaxed(dev->base + REG_TG_SEN_MODE),
			 readl_relaxed(dev->base + REG_TG_VF_CON),
			 readl_relaxed(dev->base + REG_TG_SEN_GRAB_PXL),
			 readl_relaxed(dev->base + REG_TG_SEN_GRAB_LIN),
			 gw, gh);
	}

	/*
	 * Process-context half: allocate the statistics buffer.  The

	/* K50: arm the SCQ engine before ringing the doorbell (see
	 * p_force_scq).  Mirrors stream_on()'s !enable_hsf_raw block one for
	 * one, because stream_on() is unreachable until the CQ engine already
	 * runs.  fps_ratio is taken as 1 (30 fps modes); stagger would need 3x.
	 */
	if (p_force_scq && dev->pipeline &&
	    !dev->pipeline->res_config.enable_hsf_raw) {
		u32 tstamp = readl_relaxed(dev->base + REG_TG_TIME_STAMP_CNT);
		u32 cq_en = readl_relaxed(dev->base + REG_CQ_EN);
		u32 period;

		if (tstamp == 0)
			tstamp = 1;
		period = SCQ_DEADLINE_MS * 1000 * SCQ_DEFAULT_CLK_RATE /
			 (tstamp * 2);

		writel_relaxed(period, dev->base + REG_SCQ_START_PERIOD);
		writel_relaxed(cq_en | SCQ_EN, dev->base + REG_CQ_EN);
		/* K50 Round 47: A/B on CQ_DB_EN (see p_cq_db). */
		if (p_cq_db) {
			u32 db = readl_relaxed(dev->base + REG_CQ_EN);

			if (p_cq_db == 1)
				db &= ~CQ_DB_EN;
			else
				db |= CQ_DB_EN;
			writel_relaxed(db, dev->base + REG_CQ_EN);
			dev_info_ratelimited(dev->dev,
					     "RUBENS-CQDB mode=%d cq_en=%08x\n",
					     p_cq_db,
					     readl_relaxed(dev->base + REG_CQ_EN));
		}
		writel_relaxed(CQ_THR0_MODE_IMMEDIATE | CQ_THR0_EN,
			       dev->base + REG_CQ_THR0_CTL);
		writel_relaxed(CQ_THR0_MODE_IMMEDIATE | CQ_THR0_EN,
			       dev->base + REG_CQ_SUB_THR0_CTL);
		writel_relaxed(CAMCTL_CQ_THR0_DONE_ST,
			       dev->base + REG_CTL_RAW_INT6_EN);
		writel_relaxed(BIT(10), dev->base + REG_CTL_RAW_INT7_EN);
		wmb();
		/* K50 Round 48: is THR0_DONE already latched the moment we turn
		 * INT6 on?  Distinguishes "engine never started" (0) from
		 * "done produced but consumed by another reader" (!= 0).
		 */
		if (p_cqdone_probe) {
			u32 i6a, i7a, i6b, i7b;

			i6a = readl_relaxed(dev->base + REG_CTL_RAW_INT6_STAT);
			i7a = readl_relaxed(dev->base + REG_CTL_RAW_INT7_STAT);
			udelay(50);
			i6b = readl_relaxed(dev->base + REG_CTL_RAW_INT6_STAT);
			i7b = readl_relaxed(dev->base + REG_CTL_RAW_INT7_STAT);
			dev_dbg(dev->dev,
				 "RUBENS-CQDONE initial=%d int6_en=%08x int6_stat=%08x->%08x int7_stat=%08x->%08x thr0_ctl=%08x cq_en=%08x%s",
				 initial,
				 readl_relaxed(dev->base + REG_CTL_RAW_INT6_EN),
				 i6a, i6b, i7a, i7b,
				 readl_relaxed(dev->base + REG_CQ_THR0_CTL),
				 readl_relaxed(dev->base + REG_CQ_EN),
				 (i6a | i6b) ? " <-- DONE LATCHED" : " <-- engine silent");
		}

		dev_dbg(dev->dev,
			 "RUBENS-SCQARM initial=%d tstamp=%u period=%u cq_en=0x%x thr0=0x%x int6=0x%x\n",
			 initial, tstamp, period,
			 readl_relaxed(dev->base + REG_CQ_EN),
			 readl_relaxed(dev->base + REG_CQ_THR0_CTL),
			 readl_relaxed(dev->base + REG_CTL_RAW_INT6_EN));
	}

	/* K50: replay vendor stream_on() steps 4/5 (see p_tgdb).  The arm edge
	 * must land after the pixel config of this pass is in the shadow page
	 * and before the doorbell, exactly like the vendor sequence.
	 * K50 H5: p_tgdb=2 = arm ONLY on the initial apply (vendor-faithful:
	 * the steady-state CQ carries no TG block at all, cf. cq_template.txt),
	 * 1 = arm every frame (legacy, per-frame load-edge race).
	 */
	if (p_tgdb && dev->pipeline &&
	    !dev->pipeline->res_config.enable_hsf_raw &&
	    (p_tgdb < 2 || initial)) {
		enable_tg_db(dev, 0);
		/* K50 H5: pin the shadow (inner) TG regs to the good values
		 * while the load is disabled, so the arm edge below can only
		 * latch correct values regardless of write-vs-edge phase.
		 * boot9's toggle_db snapshot found inner TG_SEN=0x06000000
		 * (reset default, CMOS_EN clear) - the load edge latching
		 * that kills the TG.  0 = off (A/B). */
		if (p_tg_pin) {
			u32 _sen = readl_relaxed(dev->base + REG_TG_SEN_MODE);
			u32 _vf = readl_relaxed(dev->base + REG_TG_VF_CON);

			_sen |= TG_SEN_MODE_CMOS_EN | TG_SEN_MODE_TIME_STP_EN;
			_vf |= TG_VFDATA_EN;
			writel_relaxed(_sen, dev->base_inner + REG_TG_SEN_MODE);
			writel_relaxed(_vf, dev->base_inner + REG_TG_VF_CON);
			wmb();
		}
		enable_tg_db(dev, 1);
		toggle_db(dev);
		dev_dbg(dev->dev,
			 "RUBENS-TGDB initial=%d path_cfg=%08x misc=%08x vf=%08x\n",
			 initial,
			 readl_relaxed(dev->base + REG_TG_PATH_CFG),
			 readl_relaxed(dev->base + REG_CTL_MISC),
			 readl_relaxed(dev->base + REG_TG_VF_CON));
	}

	if (trigger) {
		if (p_camsys_halt)
			rubens_apply_camsys_halt(dev);
		writel(CTL_CQ_THR0_START, dev->base + REG_CTL_START);
		/* Round 36: REG_CTL_RAWI_TRIG (0x00c0) is the "RAW input
		 * trigger".  vendor only writes it on the m2m / time-shared
		 * paths, so the online single-sensor flow never needs it -- but
		 * this port matches vendor everywhere else and IMGO still never
		 * produces a pass1 done, so ring it explicitly and see whether
		 * the input side starts issuing requests.
		 */
		if (p_rawi_trig) {
			writel_relaxed((u32)p_rawi_trig & 0x1f,
				       dev->base + REG_CTL_RAWI_TRIG);
			dev_dbg(dev->dev, "RUBENS-RAWI val=%d rd=%08x tg_path=%08x\n",
				 p_rawi_trig & 0x1f,
				 readl_relaxed(dev->base + REG_CTL_RAWI_TRIG),
				 readl_relaxed(dev->base + REG_TG_PATH_CFG));
		}
	}
		rubens_tgs_dev = dev;
	if (p_vendson && initial) {
		if (!rubens_vendson_inited) {
			INIT_DELAYED_WORK(&rubens_vendson_work,
					  rubens_vendson_work_fn);
			rubens_vendson_inited = true;
		}
		rubens_vendson_dev = dev;
		schedule_delayed_work(&rubens_vendson_work,
				      msecs_to_jiffies(60));
		dev_dbg(dev->dev,
			 "RUBENS-VENDSON armed: stream_on(1) in 60 ms (vf_en=%d vf=0x%08x)\n",
			 atomic_read(&dev->vf_en),
			 readl_relaxed(dev->base + REG_TG_VF_CON));
	}

	wmb(); /* make sure committed */

	/* Execution check (raw_cq_debug only): the probe table
	 * writes MOD5_EN=0x155; read it back to prove execution.
	 */
	if (raw_cq_debug) {
		u32 p0, p1;

		p0 = readl(dev->base + REG_CTL_MOD5_EN);
		mdelay(10);
		p1 = readl(dev->base + REG_CTL_MOD5_EN);
		dev_dbg(dev->dev,
			 "RUBENS-PROBE MOD5=%08x->%08x (want 155) INT6=%08x INT7=%08x CQ_EN=%08x THR0=%08x/%x/%x\n",
			 p0, p1,
			 readl(dev->base + REG_CTL_RAW_INT6_STAT),
			 readl(dev->base + REG_CTL_RAW_INT7_STAT),
			 readl(dev->base + REG_CQ_EN),
			 readl(dev->base + REG_CQ_THR0_BASEADDR),
			 readl(dev->base + REG_CQ_THR0_BASEADDR_MSB),
			 readl(dev->base + REG_CQ_THR0_DESC_SIZE));
	} else if (p_kernel_cq_only) {
		/* K50: 我们用 USINGSCQ 直写 CQ_THR0 寄存器，就不要再给 CCU 发
		 * APPLY_CQ：厂商源码里这两条是 if/else 互斥的，而我们之前的
		 * 改法把它变成了"既写寄存器又发 IPC"，每帧双份 apply。 */
	} else {
		ccu_apply_cq(dev, cq_addr, cq_size, initial, cq_offset, sub_cq_size, sub_cq_offset);
	}

	MTK_CAM_TRACE_END(BASIC);
	/* K50 (12-07): the CQ replay overwrites TG_SEN_MODE with the vendor photo
	 * value, clearing CMOS_EN/TIME_STP_EN; without CMOS_EN the TG stops
	 * grabbing and the pipe stalls (RUBENS-YUVSTALL).  Re-assert the bits
	 * right after the CQ has been applied. */
	if (p_tg_sen_keep) {
		u32 sen = readl_relaxed(dev->base + REG_TG_SEN_MODE);

		sen |= TG_SEN_MODE_CMOS_EN | TG_SEN_MODE_TIME_STP_EN;
		writel_relaxed(sen, dev->base + REG_TG_SEN_MODE);
		writel_relaxed(sen, dev->base_inner + REG_TG_SEN_MODE);
	}

}

/* sw check again for rawi dcif case */
bool is_dma_idle(struct mtk_raw_device *dev)
{
	bool ret = false;
	int chasing_stat;
	int raw_rst_stat = readl(dev->base + REG_DMA_SOFT_RST_STAT);
	int raw_rst_stat2 = readl(dev->base + REG_DMA_SOFT_RST_STAT2);
	int yuv_rst_stat = readl(dev->yuv_base + REG_DMA_SOFT_RST_STAT);

	if (raw_rst_stat2 != 0x7 || yuv_rst_stat != 0xfffffff)
		return false;

	/* check beside rawi_r2/r3/r5*/
	if (~raw_rst_stat & 0x7fffffda)
		return false;

	if (~raw_rst_stat & RST_STAT_RAWI_R2) { /* RAWI_R2 */
		chasing_stat = readl(dev->base + REG_DMA_DBG_CHASING_STATUS);
		ret = ((chasing_stat & RAWI_R2_SMI_REQ_ST) == 0 &&
		 (readl(dev->base + REG_RAWI_R2_BASE + DMA_OFFSET_SPECIAL_DCIF)
			& DC_CAMSV_STAGER_EN) &&
		 (readl(dev->base + REG_CTL_MOD6_EN) & 0x1))
			? true:false;
		dev_info(dev->dev, "%s: chasing_stat: 0x%llx ret=%d\n",
				__func__, chasing_stat, ret);
	}
	if (~raw_rst_stat & RST_STAT_RAWI_R3) {
		chasing_stat = readl(dev->base + REG_DMA_DBG_CHASING_STATUS);
		ret = ((chasing_stat & RAWI_R3_SMI_REQ_ST) == 0 &&
		 (readl(dev->base + REG_RAWI_R3_BASE + DMA_OFFSET_SPECIAL_DCIF)
			& DC_CAMSV_STAGER_EN) &&
		 (readl(dev->base + REG_CTL_MOD6_EN) & 0x80))
			? true:false;
		dev_info(dev->dev, "%s: chasing_stat: 0x%llx, ret=%d\n",
				__func__, chasing_stat, ret);
	}
	if (~raw_rst_stat & RST_STAT_RAWI_R5) {
		chasing_stat = readl(dev->base + REG_DMA_DBG_CHASING_STATUS2);
		ret = ((chasing_stat & RAWI_R5_SMI_REQ_ST) == 0 &&
		 (readl(dev->base + REG_RAWI_R5_BASE + DMA_OFFSET_SPECIAL_DCIF)
			& DC_CAMSV_STAGER_EN) &&
		 (readl(dev->base + REG_CTL_MOD6_EN) & 0x1000))
			? true:false;
		dev_info(dev->dev, "%s: chasing_stat: 0x%llx, ret=%d\n",
				__func__, chasing_stat, ret);
	}

	return ret;
}

/*
 * K50/rubens: port of the MRAW "cold block" fix (mtk_cam-mraw.c
 * mtk_mraw_assert_module_gate + mraw_reset).  The RAW block's per-module
 * clocks live in the camsys_rawa syscon (0x1a04f000).  In the MTK setclr
 * gate convention (clk-gate.c mtk_cg_enable -> clr_ofs 0x8, sta bit == 0
 * means enabled), a closed gate makes the whole RAW register block read as
 * zero.  Re-assert the gate directly: clr register 0x8, shifts 0..2 for
 * larbx/cam/camtg.
 */
static int p_rawgate;
module_param(p_rawgate, int, 0644);
MODULE_PARM_DESC(p_rawgate, "K50: write camsys_rawa SW_RST before raw reset (default 0)");

static void mtk_raw_assert_module_gate(struct mtk_raw_device *dev)
{
	static struct regmap *rawa_clk;
	unsigned int sta_before = 0, sta_after = 0;
	int ret;

	if (!rawa_clk) {
		rawa_clk = syscon_regmap_lookup_by_compatible(
					"mediatek,mt6895-camsys_rawa");
		if (IS_ERR(rawa_clk)) {
			rawa_clk = NULL;
			pr_info("K50-RAWGATE: camsys_rawa syscon not found\n");
			return;
		}
	}

	regmap_read(rawa_clk, 0x0, &sta_before);
	ret = regmap_write(rawa_clk, 0x8, BIT(0) | BIT(1) | BIT(2));
	regmap_read(rawa_clk, 0x0, &sta_after);

	dev_info(dev->dev,
		 "K50-RAWGATE sta_before=0x%x write=%d sta_after=0x%x\n",
		 sta_before, ret, sta_after);
}

void reset(struct mtk_raw_device *dev)
{
	int sw_ctl;
	int ret;
	int attempt;

	dev_dbg(dev->dev, "%s\n", __func__);

	/* Disable all DMA DCM before reset */
	writel(0x00000fff, dev->base + REG_CTL_RAW_MOD5_DCM_DIS);
	writel(0x0007ffff, dev->base + REG_CTL_RAW_MOD6_DCM_DIS);
	writel(0xffffffff, dev->yuv_base + REG_CTL_RAW_MOD5_DCM_DIS);

	/* enable CQI_R1 ~ R4 before reset and make sure loaded to inner */
	writel(readl(dev->base + REG_CTL_MOD6_EN) | 0x78000,
	       dev->base + REG_CTL_MOD6_EN);
	toggle_db(dev);

	/*
	 * K50/rubens: cold block never acks the reset (MRAW-style deadlock).
	 * If CTL_EN is still 0 the block was never enabled, so the SW_CTL
	 * reset write cannot land and the poll below times out.  Enable it
	 * with the vendor CTL_EN value first (p_ctl_en, default 0x15) so the
	 * first reset can be acked.  Untested hypothesis ported from MRAW.
	 */
	if (!readl(dev->base + REG_CTL_EN)) {
		writel(p_ctl_en, dev->base + REG_CTL_EN);
		wmb(); /* make sure committed */
		dev_info(dev->dev,
			 "K50-RAWRST cold block: wrote CTL_EN=0x%x\n", p_ctl_en);
	}

	if (p_rawgate)
		mtk_raw_assert_module_gate(dev);

	/* retry the reset up to 5 times (MRAW-style), 100ms timeout each */
	for (attempt = 0; attempt < 5; attempt++) {
		writel(0, dev->base + REG_CTL_SW_CTL);
		writel(1, dev->base + REG_CTL_SW_CTL);
		wmb(); /* make sure committed */

		ret = readx_poll_timeout(readl, dev->base + REG_CTL_SW_CTL,
					 sw_ctl, sw_ctl & 0x2,
					 1 /* delay, us */,
					 100000 /* timeout, us */);
		if (!ret)
			break;

		dev_info(dev->dev, "%s: timeout (attempt %d)\n",
			 __func__, attempt + 1);
	}

	if (ret < 0 && !is_dma_idle(dev)) {
		dev_info(dev->dev,
			 "%s: timeout: tg_sen_mode: 0x%x, ctl_en: 0x%x, mod6_en: 0x%x, ctl_sw_ctl:0x%x, frame_no:0x%x,rst_stat:0x%x,rst_stat2:0x%x,yuv_rst_stat:0x%x,cg_con:0x%x,sw_rst:0x%x\n",
			 __func__,
			 readl(dev->base + REG_TG_SEN_MODE),
			 readl(dev->base + REG_CTL_EN),
			 readl(dev->base + REG_CTL_MOD6_EN),
			 readl(dev->base + REG_CTL_SW_CTL),
			 readl(dev->base + REG_FRAME_SEQ_NUM),
			 readl(dev->base + REG_DMA_SOFT_RST_STAT),
			 readl(dev->base + REG_DMA_SOFT_RST_STAT2),
			 readl(dev->yuv_base + REG_DMA_SOFT_RST_STAT),
			 readl(dev->cam->base + REG_CAMSYS_CG_CON),
			 readl(dev->cam->base + REG_CAMSYS_SW_RST));

		/* check dma cmd cnt */
		mtk_cam_sw_reset_check(dev->dev, dev->base + CAMDMATOP_BASE,
			dbg_ulc_cmd_cnt, ARRAY_SIZE(dbg_ulc_cmd_cnt));
		mtk_cam_sw_reset_check(dev->dev, dev->base + CAMDMATOP_BASE,
			dbg_ori_cmd_cnt, ARRAY_SIZE(dbg_ori_cmd_cnt));

		mtk_smi_dbg_hang_detect("camsys");

		goto RESET_FAILURE;
	}

	/* do hw rst */
	writel(4, dev->base + REG_CTL_SW_CTL);
	writel(0, dev->base + REG_CTL_SW_CTL);

RESET_FAILURE:
	/* Enable all DMA DCM back */
	writel(0x0, dev->base + REG_CTL_RAW_MOD5_DCM_DIS);
	writel(0x0, dev->base + REG_CTL_RAW_MOD6_DCM_DIS);
	writel(0x0, dev->yuv_base + REG_CTL_RAW_MOD5_DCM_DIS);

	wmb(); /* make sure committed */
}

static void reset_reg(struct mtk_raw_device *dev)
{
	int cq_en, sw_done, sw_sub_ctl;

	dev_dbg(dev->dev,
			 "[%s++] CQ_EN/SW_SUB_CTL/SW_DONE [in] 0x%x/0x%x/0x%x [out] 0x%x/0x%x/0x%x\n",
			 __func__,
			 readl_relaxed(dev->base_inner + REG_CQ_EN),
			 readl_relaxed(dev->base_inner + REG_CTL_SW_SUB_CTL),
			 readl_relaxed(dev->base_inner + REG_CTL_SW_PASS1_DONE),
			 readl_relaxed(dev->base + REG_CQ_EN),
			 readl_relaxed(dev->base + REG_CTL_SW_SUB_CTL),
			 readl_relaxed(dev->base + REG_CTL_SW_PASS1_DONE));

	cq_en = readl_relaxed(dev->base_inner + REG_CQ_EN);
	sw_done = readl_relaxed(dev->base_inner + REG_CTL_SW_PASS1_DONE);
	sw_sub_ctl = readl_relaxed(dev->base_inner + REG_CTL_SW_SUB_CTL);

	cq_en = cq_en & (~SCQ_SUBSAMPLE_EN) & (~SCQ_STAGGER_MODE);
	writel(cq_en, dev->base_inner + REG_CQ_EN);
	writel(cq_en, dev->base + REG_CQ_EN);

	dev_dbg(dev->dev, "[--] try to disable SCQ_STAGGER_MODE: CQ_EN(0x%x)\n",
		cq_en);

	writel(sw_done & (~SW_DONE_SAMPLE_EN), dev->base_inner + REG_CTL_SW_PASS1_DONE);
	writel(sw_done & (~SW_DONE_SAMPLE_EN), dev->base + REG_CTL_SW_PASS1_DONE);

	writel(0, dev->base_inner + REG_CTL_SW_SUB_CTL);
	writel(0, dev->base + REG_CTL_SW_SUB_CTL);

	wmb(); /* make sure committed */

	dev_dbg(dev->dev,
			 "[%s--] CQ_EN/SW_SUB_CTL/SW_DONE [in] 0x%x/0x%x/0x%x [out] 0x%x/0x%x/0x%x\n",
			 __func__,
			 readl_relaxed(dev->base_inner + REG_CQ_EN),
			 readl_relaxed(dev->base_inner + REG_CTL_SW_SUB_CTL),
			 readl_relaxed(dev->base_inner + REG_CTL_SW_PASS1_DONE),
			 readl_relaxed(dev->base + REG_CQ_EN),
			 readl_relaxed(dev->base + REG_CTL_SW_SUB_CTL),
			 readl_relaxed(dev->base + REG_CTL_SW_PASS1_DONE));
}

void dump_aa_info(struct mtk_cam_ctx *ctx,
					struct mtk_ae_debug_data *ae_info)
{
	struct mtk_raw_device *raw_dev = NULL;
	struct mtk_raw_pipeline *pipe = ctx->pipe;
	int i;

	for (i = 0; i < ctx->cam->num_raw_drivers; i++) {
		if (pipe->enabled_raw & (1 << i)) {
			struct device *dev = ctx->cam->raw.devs[i];

			raw_dev = dev_get_drvdata(dev);
			ae_info->OBC_R1_Sum[0] +=
				((u64)readl(raw_dev->base + OFFSET_OBC_R1_R_SUM_H) << 32) |
				readl(raw_dev->base + OFFSET_OBC_R1_R_SUM_L);
			ae_info->OBC_R2_Sum[0] +=
				((u64)readl(raw_dev->base + OFFSET_OBC_R2_R_SUM_H) << 32) |
				readl(raw_dev->base + OFFSET_OBC_R2_R_SUM_L);
			ae_info->OBC_R3_Sum[0] +=
				((u64)readl(raw_dev->base + OFFSET_OBC_R3_R_SUM_H) << 32) |
				readl(raw_dev->base + OFFSET_OBC_R3_R_SUM_L);
			ae_info->LTM_Sum[0] +=
				((u64)readl(raw_dev->base + REG_LTM_AE_DEBUG_R_MSB) << 32) |
				readl(raw_dev->base + REG_LTM_AE_DEBUG_R_LSB);
			ae_info->AA_Sum[0] +=
				((u64)readl(raw_dev->base + REG_AA_R_SUM_H) << 32) |
				readl(raw_dev->base + REG_AA_R_SUM_L);

			ae_info->OBC_R1_Sum[1] +=
				((u64)readl(raw_dev->base + OFFSET_OBC_R1_B_SUM_H) << 32) |
				readl(raw_dev->base + OFFSET_OBC_R1_B_SUM_L);
			ae_info->OBC_R2_Sum[1] +=
				((u64)readl(raw_dev->base + OFFSET_OBC_R2_B_SUM_H) << 32) |
				readl(raw_dev->base + OFFSET_OBC_R2_B_SUM_L);
			ae_info->OBC_R3_Sum[1] +=
				((u64)readl(raw_dev->base + OFFSET_OBC_R3_B_SUM_H) << 32) |
				readl(raw_dev->base + OFFSET_OBC_R3_B_SUM_L);
			ae_info->LTM_Sum[1] +=
				((u64)readl(raw_dev->base + REG_LTM_AE_DEBUG_B_MSB) << 32) |
				readl(raw_dev->base + REG_LTM_AE_DEBUG_B_LSB);
			ae_info->AA_Sum[1] +=
				((u64)readl(raw_dev->base + REG_AA_B_SUM_H) << 32) |
				readl(raw_dev->base + REG_AA_B_SUM_L);

			ae_info->OBC_R1_Sum[2] +=
				((u64)readl(raw_dev->base + OFFSET_OBC_R1_GR_SUM_H) << 32) |
				readl(raw_dev->base + OFFSET_OBC_R1_GR_SUM_L);
			ae_info->OBC_R2_Sum[2] +=
				((u64)readl(raw_dev->base + OFFSET_OBC_R2_GR_SUM_H) << 32) |
				readl(raw_dev->base + OFFSET_OBC_R2_GR_SUM_L);
			ae_info->OBC_R3_Sum[2] +=
				((u64)readl(raw_dev->base + OFFSET_OBC_R3_GR_SUM_H) << 32) |
				readl(raw_dev->base + OFFSET_OBC_R3_GR_SUM_L);
			ae_info->LTM_Sum[2] +=
				((u64)readl(raw_dev->base + REG_LTM_AE_DEBUG_GR_MSB) << 32) |
				readl(raw_dev->base + REG_LTM_AE_DEBUG_GR_LSB);
			ae_info->AA_Sum[2] +=
				((u64)readl(raw_dev->base + REG_AA_GR_SUM_H) << 32) |
				readl(raw_dev->base + REG_AA_GR_SUM_L);

			ae_info->OBC_R1_Sum[3] +=
				((u64)readl(raw_dev->base + OFFSET_OBC_R1_GB_SUM_H) << 32) |
				readl(raw_dev->base + OFFSET_OBC_R1_GB_SUM_L);
			ae_info->OBC_R2_Sum[3] +=
				((u64)readl(raw_dev->base + OFFSET_OBC_R2_GB_SUM_H) << 32) |
				readl(raw_dev->base + OFFSET_OBC_R2_GB_SUM_L);
			ae_info->OBC_R3_Sum[3] +=
				((u64)readl(raw_dev->base + OFFSET_OBC_R3_GB_SUM_H) << 32) |
				readl(raw_dev->base + OFFSET_OBC_R3_GB_SUM_L);
			ae_info->LTM_Sum[3] +=
				((u64)readl(raw_dev->base + REG_LTM_AE_DEBUG_GB_MSB) << 32) |
				readl(raw_dev->base + REG_LTM_AE_DEBUG_GB_LSB);
			ae_info->AA_Sum[3] +=
				((u64)readl(raw_dev->base + REG_AA_GB_SUM_H) << 32) |
				readl(raw_dev->base + REG_AA_GB_SUM_L);
		}
	}
}

static int reset_msgfifo(struct mtk_raw_device *dev)
{
	atomic_set(&dev->is_fifo_overflow, 0);
	return kfifo_init(&dev->msg_fifo, dev->msg_buffer, dev->fifo_size);
}

extern atomic_t rubens_c_fifo_drop;

/* K50 (12-17): the queue-full print is diagnostics only; keep it behind a
 * parameter so it cannot flood the log in normal use. */
static int p_fdfull_dbg;
module_param(p_fdfull_dbg, int, 0644);
MODULE_PARM_DESC(p_fdfull_dbg, "K50: log FDFULL (queue length at a drop)");

static int push_msgfifo(struct mtk_raw_device *dev,
			struct mtk_camsys_irq_info *info)
{
	int len;

	if (unlikely(kfifo_avail(&dev->msg_fifo) < sizeof(*info))) {
		atomic_set(&dev->is_fifo_overflow, 1);
		atomic_inc(&rubens_c_fifo_drop);
		/* K50 (12-17): show how full the queue actually is when we drop.
		 * 256 entries were allocated, so a drop here should mean the
		 * consumer is stalled for seconds - if kfifo_len() is small
		 * instead, the capacity assumption is wrong. */
		if (p_fdfull_dbg)
			dev_info_ratelimited(dev->dev,
					     "RUBENS-FDFULL len=%u avail=%u size=%u\n",
					     kfifo_len(&dev->msg_fifo),
					     kfifo_avail(&dev->msg_fifo),
					     (unsigned int)sizeof(*info));
		return -1;
	}

	len = kfifo_in(&dev->msg_fifo, info, sizeof(*info));
	WARN_ON(len != sizeof(*info));

	return 0;
}

#define FIFO_THRESHOLD(FIFO_SIZE, HEIGHT_RATIO, LOW_RATIO) \
	(((FIFO_SIZE * HEIGHT_RATIO) & 0xFFF) << 16 | \
	((FIFO_SIZE * LOW_RATIO) & 0xFFF))

void set_fifo_threshold(void __iomem *dma_base)
{
	int fifo_size = 0;

	fifo_size = readl_relaxed(dma_base + DMA_OFFSET_CON0) & 0xFFF;

	writel_relaxed((0x1 << 28) | FIFO_THRESHOLD(fifo_size, 1/4, 1/8),
			dma_base + DMA_OFFSET_CON1);
	writel_relaxed((0x1 << 28) | FIFO_THRESHOLD(fifo_size, 1/2, 3/8),
			dma_base + DMA_OFFSET_CON2);
	writel_relaxed((0x1 << 31) | FIFO_THRESHOLD(fifo_size, 2/3, 13/24),
			dma_base + DMA_OFFSET_CON3);
	writel_relaxed((0x1 << 31) | FIFO_THRESHOLD(fifo_size, 3/8, 1/4),
			dma_base + DMA_OFFSET_CON4);
}

void toggle_db(struct mtk_raw_device *dev)
{
	int value;
	u32 val_cfg, val_dcif_ctl, val_sen;

	value = readl_relaxed(dev->base + REG_CTL_MISC);
	val_cfg = readl_relaxed(dev->base_inner + REG_TG_PATH_CFG);
	val_dcif_ctl = readl_relaxed(dev->base_inner + REG_TG_DCIF_CTL);
	val_sen = readl_relaxed(dev->base_inner + REG_TG_SEN_MODE);
	writel_relaxed(value & ~CTL_DB_EN, dev->base + REG_CTL_MISC);
	wmb(); /* TBC */
	writel_relaxed(value | CTL_DB_EN, dev->base + REG_CTL_MISC);
	wmb(); /* TBC */
	dev_info(dev->dev, "%s,  read inner AsIs->ToBe TG_PATH_CFG:0x%x->0x%x, TG_DCIF:0x%x->0x%x, TG_SEN:0x%x->0x%x\n",
		__func__,
			val_cfg,
			readl_relaxed(dev->base_inner + REG_TG_PATH_CFG),
			val_dcif_ctl,
			readl_relaxed(dev->base_inner + REG_TG_DCIF_CTL),
			val_sen,
			readl_relaxed(dev->base_inner + REG_TG_SEN_MODE));
}

void enable_tg_db(struct mtk_raw_device *dev, int en)
{
	int value;
	u32 val_cfg, val_dcif_ctl, val_sen;

	value = readl_relaxed(dev->base_inner + REG_TG_PATH_CFG);
	if (en == 0) { /*disable tg db*/
		val_cfg = readl_relaxed(dev->base_inner + REG_TG_PATH_CFG);
		val_dcif_ctl = readl_relaxed(dev->base_inner + REG_TG_DCIF_CTL);
		val_sen = readl_relaxed(dev->base_inner + REG_TG_SEN_MODE);
		writel_relaxed(value | TG_DB_LOAD_DIS, dev->base + REG_TG_PATH_CFG);
		wmb(); /* TBC */
		dev_dbg(dev->dev, "%s disable,  TG_PATH_CFG:0x%x->0x%x, TG_DCIF:0x%x->0x%x, TG_SEN:0x%x->0x%x\n",
		__func__,
			val_cfg,
			readl_relaxed(dev->base_inner + REG_TG_PATH_CFG),
			val_dcif_ctl,
			readl_relaxed(dev->base_inner + REG_TG_DCIF_CTL),
			val_sen,
			readl_relaxed(dev->base_inner + REG_TG_SEN_MODE));
	} else { /*enable tg db*/
		writel_relaxed(value & ~TG_DB_LOAD_DIS, dev->base + REG_TG_PATH_CFG);
		wmb(); /* TBC */
		dev_dbg(dev->dev, "%s enable, TG_PATH_CFG:0x%x\n", __func__, value);
	}
}

/*
 * RUBENS: the vendor tree (isp_reverse/dl/xiaomi-rubens-s-oss) programs the
 * CAMSYS halt / ultra-urgent controls inside init_dma_threshold(): 0x1 into
 * HALT1..6_EN, ULTRA_HALT1..6_EN and PREULTRA_HALT1..6_EN of cam_dev->base.
 * Our port only ever wrote HALT1/2 (CAMSV DMA ports) and HALT5/6 (raw/yuv
 * urgent ports); the other fourteen stayed 0.  0 = keep the port behaviour,
 * 1 = add only the writes we never did, 2 = replay the vendor values for all
 * eighteen registers (overrides the port-id writes above).  Read-only when 0.
 */
module_param(p_camsys_halt, int, 0644);

static void rubens_apply_camsys_halt(struct mtk_raw_device *dev)
{
	static const u32 halt[] = { REG_HALT1_EN, REG_HALT2_EN, REG_HALT3_EN,
				    REG_HALT4_EN, REG_HALT5_EN, REG_HALT6_EN };
	static const u32 ultra[] = { REG_ULTRA_HALT1_EN, REG_ULTRA_HALT2_EN,
				     REG_ULTRA_HALT3_EN, REG_ULTRA_HALT4_EN,
				     REG_ULTRA_HALT5_EN, REG_ULTRA_HALT6_EN };
	static const u32 pre[] = { REG_PREULTRA_HALT1_EN, REG_PREULTRA_HALT2_EN,
				   REG_PREULTRA_HALT3_EN, REG_PREULTRA_HALT4_EN,
				   REG_PREULTRA_HALT5_EN, REG_PREULTRA_HALT6_EN };
	void __iomem *base;
	int i;

	if (!p_camsys_halt || !dev || !dev->cam)
		return;
	base = dev->cam->base;
	if (!base)
		return;

	if (p_camsys_halt >= 2) {
		for (i = 0; i < 6; i++)
			writel_relaxed(0x1, base + halt[i]);
	} else {
		writel_relaxed(0x1, base + REG_HALT3_EN);
		writel_relaxed(0x1, base + REG_HALT4_EN);
	}
	for (i = 0; i < 6; i++)
		writel_relaxed(0x1, base + ultra[i]);
	for (i = 0; i < 6; i++)
		writel_relaxed(0x1, base + pre[i]);
	wmb();

	dev_info(dev->dev,
		 "RUBENS-HALTW mode=%d h1=%08x h2=%08x h3=%08x h4=%08x h5=%08x h6=%08x u1=%08x p1=%08x\n",
		 p_camsys_halt,
		 readl_relaxed(base + REG_HALT1_EN),
		 readl_relaxed(base + REG_HALT2_EN),
		 readl_relaxed(base + REG_HALT3_EN),
		 readl_relaxed(base + REG_HALT4_EN),
		 readl_relaxed(base + REG_HALT5_EN),
		 readl_relaxed(base + REG_HALT6_EN),
		 readl_relaxed(base + REG_ULTRA_HALT1_EN),
		 readl_relaxed(base + REG_PREULTRA_HALT1_EN));
}

static void init_dma_threshold(struct mtk_raw_device *dev)
{
	struct mtk_cam_device *cam_dev;
	struct mtk_yuv_device *yuv_dev = get_yuv_dev(dev);
	bool is_srt = mtk_cam_is_srt(dev->pipeline->hw_mode);
	unsigned int raw_urgent, yuv_urgent;

	cam_dev = dev->cam;

	dev_info(dev->dev, "%s: SRT:%d\n", __func__, is_srt);

	set_fifo_threshold(dev->base + REG_IMGO_R1_BASE);
	set_fifo_threshold(dev->base + REG_FHO_R1_BASE);
	set_fifo_threshold(dev->base + REG_AAHO_R1_BASE);
	set_fifo_threshold(dev->base + REG_PDO_R1_BASE);
	set_fifo_threshold(dev->base + REG_AAO_R1_BASE);
	set_fifo_threshold(dev->base + REG_AFO_R1_BASE);
	set_fifo_threshold(dev->base + REG_LTMSO_R1_BASE);
	set_fifo_threshold(dev->base + REG_TSFSO_R1_BASE);
	set_fifo_threshold(dev->base + REG_TSFSO_R2_BASE);
	set_fifo_threshold(dev->base + REG_FLKO_R1_BASE);
	set_fifo_threshold(dev->base + REG_UFEO_R1_BASE);

	set_fifo_threshold(dev->yuv_base + REG_YUVO_R1_BASE);
	set_fifo_threshold(dev->yuv_base + REG_YUVBO_R1_BASE);
	set_fifo_threshold(dev->yuv_base + REG_YUVCO_R1_BASE);
	set_fifo_threshold(dev->yuv_base + REG_YUVO_R3_BASE);
	set_fifo_threshold(dev->yuv_base + REG_YUVBO_R3_BASE);
	set_fifo_threshold(dev->yuv_base + REG_YUVCO_R3_BASE);
	set_fifo_threshold(dev->yuv_base + REG_YUVO_R2_BASE);
	set_fifo_threshold(dev->yuv_base + REG_YUVBO_R2_BASE);
	set_fifo_threshold(dev->yuv_base + REG_YUVO_R4_BASE);
	set_fifo_threshold(dev->yuv_base + REG_YUVBO_R4_BASE);
	set_fifo_threshold(dev->yuv_base + REG_YUVO_R5_BASE);
	set_fifo_threshold(dev->yuv_base + REG_YUVBO_R5_BASE);
	set_fifo_threshold(dev->yuv_base + REG_RZH1N2TO_R1_BASE);
	set_fifo_threshold(dev->yuv_base + REG_RZH1N2TBO_R1_BASE);
	set_fifo_threshold(dev->yuv_base + REG_RZH1N2TO_R2_BASE);
	set_fifo_threshold(dev->yuv_base + REG_RZH1N2TO_R3_BASE);
	set_fifo_threshold(dev->yuv_base + REG_RZH1N2TBO_R3_BASE);
	set_fifo_threshold(dev->yuv_base + REG_DRZS4NO_R1_BASE);
	set_fifo_threshold(dev->yuv_base + REG_DRZS4NO_R2_BASE);
	set_fifo_threshold(dev->yuv_base + REG_DRZS4NO_R3_BASE);
	set_fifo_threshold(dev->yuv_base + REG_ACTSO_R1_BASE);
	set_fifo_threshold(dev->yuv_base + REG_TNCSO_R1_BASE);
	set_fifo_threshold(dev->yuv_base + REG_TNCSBO_R1_BASE);
	set_fifo_threshold(dev->yuv_base + REG_TNCSHO_R1_BASE);
	set_fifo_threshold(dev->yuv_base + REG_TNCSYO_R1_BASE);

	set_fifo_threshold(dev->base + REG_RAWI_R2_BASE);
	set_fifo_threshold(dev->base + REG_UFDI_R2_BASE);
	set_fifo_threshold(dev->base + REG_RAWI_R3_BASE);
	set_fifo_threshold(dev->base + REG_UFDI_R3_BASE);
	set_fifo_threshold(dev->base + REG_CQI_R1_BASE);
	set_fifo_threshold(dev->base + REG_CQI_R2_BASE);
	set_fifo_threshold(dev->base + REG_CQI_R3_BASE);
	set_fifo_threshold(dev->base + REG_CQI_R4_BASE);
	set_fifo_threshold(dev->base + REG_LSCI_R1_BASE);
	set_fifo_threshold(dev->base + REG_BPCI_R1_BASE);
	set_fifo_threshold(dev->base + REG_BPCI_R2_BASE);
	set_fifo_threshold(dev->base + REG_BPCI_R3_BASE);
	set_fifo_threshold(dev->base + REG_PDI_R1_BASE);
	set_fifo_threshold(dev->base + REG_AAI_R1_BASE);
	set_fifo_threshold(dev->base + REG_CACI_R1_BASE);
	set_fifo_threshold(dev->base + REG_RAWI_R5_BASE);
	set_fifo_threshold(dev->base + REG_RAWI_R6_BASE);

	// TODO: move HALT1,2 to camsv
	writel_relaxed(CAMSV_1_WDMA_PORT, cam_dev->base + REG_HALT1_EN);
	writel_relaxed(CAMSV_2_WDMA_PORT, cam_dev->base + REG_HALT2_EN);

	switch (dev->id) {
	case MTKCAM_SUBDEV_RAW_0:
		raw_urgent = REG_HALT5_EN;
		yuv_urgent = REG_HALT6_EN;
		break;
	case MTKCAM_SUBDEV_RAW_1:
		raw_urgent = REG_HALT7_EN;
		yuv_urgent = REG_HALT8_EN;
		break;
	case MTKCAM_SUBDEV_RAW_2:
		raw_urgent = REG_HALT9_EN;
		yuv_urgent = REG_HALT10_EN;
		break;
	default:
		dev_info(dev->dev, "%s: unknown raw id %d\n", __func__, dev->id);
		return;
	}

	if (is_srt) {
		writel_relaxed(0x0, cam_dev->base + raw_urgent);
		writel_relaxed(0x0, cam_dev->base + yuv_urgent);

		/* K50: 本机没有 mtk-smi larb 设备（DT 无 larb 节点），larb_pdev 为 NULL */
		if (dev->larb_pdev)
			mtk_smi_larb_ultra_dis(&dev->larb_pdev->dev, true);
		if (yuv_dev && yuv_dev->larb_pdev)
			mtk_smi_larb_ultra_dis(&yuv_dev->larb_pdev->dev, true);
	} else {
		writel_relaxed(RAW_WDMA_PORT, cam_dev->base + raw_urgent);
		writel_relaxed(YUV_WDMA_PORT, cam_dev->base + yuv_urgent);

		if (dev->larb_pdev)
			mtk_smi_larb_ultra_dis(&dev->larb_pdev->dev, false);
		if (yuv_dev && yuv_dev->larb_pdev)
			mtk_smi_larb_ultra_dis(&yuv_dev->larb_pdev->dev, false);
	}

	rubens_apply_camsys_halt(dev);
}

int get_fps_ratio(struct mtk_raw_device *dev)
{
	int fps, fps_ratio;

	fps = (dev->pipeline->res_config.interval.numerator > 0) ?
			(dev->pipeline->res_config.interval.denominator /
			dev->pipeline->res_config.interval.numerator) : 0;
	if (fps <= 30)
		fps_ratio = 1;
	else if (fps <= 60)
		fps_ratio = 2;
	else
		fps_ratio = 1;

	return fps_ratio;
}

int mtk_cam_get_subsample_ratio(int raw_feature)
{
	int sub_ratio = 0;
	int sub_value = raw_feature & MTK_CAM_FEATURE_SUBSAMPLE_MASK;

	switch (sub_value) {
	case HIGHFPS_2_SUBSAMPLE:
		sub_ratio = 1;
		break;
	case HIGHFPS_4_SUBSAMPLE:
		sub_ratio = 3;
		break;
	case HIGHFPS_8_SUBSAMPLE:
		sub_ratio = 7;
		break;
	case HIGHFPS_16_SUBSAMPLE:
		sub_ratio = 15;
		break;
	case HIGHFPS_32_SUBSAMPLE:
		sub_ratio = 31;
		break;
	default:
		sub_ratio = 0;
	}

	return sub_ratio;
}

void stagger_enable(struct mtk_raw_device *dev)
{
	u32 val;

	val = readl_relaxed(dev->base + REG_CQ_EN);
	writel_relaxed(val | SCQ_STAGGER_MODE, dev->base + REG_CQ_EN);
	wmb(); /* TBC */
	dev->stagger_en = 1;
	dev_dbg(dev->dev, "%s - CQ_EN:0x%x->0x%x, TG_PATH_CFG:0x%x, TG_DCIF:0x%x, TG_SEN:0x%x\n",
		__func__, val,
			readl_relaxed(dev->base + REG_CQ_EN),
			readl_relaxed(dev->base + REG_TG_PATH_CFG),
			readl_relaxed(dev->base + REG_TG_DCIF_CTL),
			readl_relaxed(dev->base + REG_TG_SEN_MODE));

}

void stagger_disable(struct mtk_raw_device *dev)
{
	u32 val;

	val = readl_relaxed(dev->base + REG_CQ_EN);
	writel_relaxed(val & (~SCQ_STAGGER_MODE), dev->base + REG_CQ_EN);
	wmb(); /* TBC */
	dev->stagger_en = 0;
	dev_dbg(dev->dev, "%s - CQ_EN:0x%x->0x%x, TG_PATH_CFG:0x%x, TG_DCIF:0x%x, TG_SEN:0x%x\n",
		__func__,
			val,
			readl_relaxed(dev->base + REG_CQ_EN),
			readl_relaxed(dev->base + REG_TG_PATH_CFG),
			readl_relaxed(dev->base + REG_TG_DCIF_CTL),
			readl_relaxed(dev->base + REG_TG_SEN_MODE));
}

static void subsample_set_sensor_time(struct mtk_raw_device *dev)
{
	dev->sub_sensor_ctrl_en = true;
	dev->set_sensor_idx =
		mtk_cam_get_subsample_ratio(dev->pipeline->feature_active) - 1;
	dev->cur_vsync_idx = -1;
}

void subsample_enable(struct mtk_raw_device *dev)
{
	u32 val;
	u32 sub_ratio = mtk_cam_get_subsample_ratio(
			dev->pipeline->feature_active);

	subsample_set_sensor_time(dev);

	val = readl_relaxed(dev->base + REG_CQ_EN);
	writel_relaxed(val | SCQ_SUBSAMPLE_EN, dev->base + REG_CQ_EN);
	writel_relaxed(SW_DONE_SAMPLE_EN | sub_ratio,
		dev->base + REG_CTL_SW_PASS1_DONE);
	writel_relaxed(SW_DONE_SAMPLE_EN | sub_ratio,
		dev->base_inner + REG_CTL_SW_PASS1_DONE);
	wmb(); /* TBC */
	dev_dbg(dev->dev, "%s - REG_CQ_EN:0x%x ,REG_CTL_SW_PASS1_DONE:0x%8x\n",
			__func__,
			readl_relaxed(dev->base + REG_CQ_EN),
			readl_relaxed(dev->base + REG_CTL_SW_PASS1_DONE));
}

void initialize(struct mtk_raw_device *dev, int is_slave)
{
#if USINGSCQ
	u32 val;

	val = readl_relaxed(dev->base + REG_CQ_EN);
	if (p_nodb)
		val &= ~CQ_DB_EN;
	if (p_no_scq) {
		/* legacy CQ: leave SCQ_EN off entirely */
		writel_relaxed(val, dev->base + REG_CQ_EN);
	} else {
		writel_relaxed(val | SCQ_EN, dev->base + REG_CQ_EN);

		writel_relaxed(0xffffffff, dev->base + REG_SCQ_START_PERIOD);
	}
#endif

	writel_relaxed(CQ_THR0_MODE_IMMEDIATE | CQ_THR0_EN,
		       dev->base + REG_CQ_THR0_CTL);
	writel_relaxed(CQ_THR0_MODE_IMMEDIATE | CQ_THR0_EN,
		       dev->base + REG_CQ_SUB_THR0_CTL);
	writel_relaxed(CAMCTL_CQ_THR0_DONE_ST, dev->base + REG_CTL_RAW_INT6_EN);
	writel_relaxed(BIT(10), dev->base + REG_CTL_RAW_INT7_EN);

	dev->is_slave = is_slave;
	dev->sof_count = 0;
	dev->vsync_count = 0;
	dev->sub_sensor_ctrl_en = false;
	dev->time_shared_busy = 0;
	atomic_set(&dev->vf_en, 0);
	dev->stagger_en = 0;
	reset_msgfifo(dev);

	init_dma_threshold(dev);

	/* Workaround: disable FLKO error_sof: double sof error
	 *   HW will send FLKO dma error when
	 *      FLKO rcnt = 0 (not going to output this frame)
	 *      However, HW_PASS1_DONE still comes as expected
	 */
	writel_relaxed(0xFFFE0000,
		       dev->base + REG_FLKO_R1_BASE + DMA_OFFSET_ERR_STAT);

	dev_dbg(dev->dev, "%s - REG_CQ_EN:0x%x ,REG_CQ_THR0_CTL:0x%8x\n",
		__func__,
			readl_relaxed(dev->base + REG_CQ_EN),
			readl_relaxed(dev->base + REG_CQ_THR0_CTL));

}

static void immediate_stream_off_log(struct mtk_raw_device *dev, char *reg_name,
				     void __iomem *base,
				     void __iomem *base_inner,
				     u32 offset, u32 cur_val, u32 cfg_val)
{
	u32 read_val, read_val_2;

	read_val = readl_relaxed(base_inner + offset);
	read_val_2 = readl_relaxed(base + offset);
	dev_dbg(dev->dev,
		"%s:%s: before: r(0x%x), w(0x%x), after:in(0x%llx:0x%x),out(0x%llx:0x%x)\n",
		__func__, reg_name, cur_val, cfg_val,
		base_inner + offset, read_val,
		base + offset, read_val_2);
}

void immediate_stream_off(struct mtk_raw_device *dev)

{
	u32 chk_val, cur_val, cfg_val;
	u32 offset;

	atomic_set(&dev->vf_en, 0);


	writel_relaxed(~CQ_THR0_EN, dev->base + REG_CQ_THR0_CTL);
	wmb(); /* make sure committed */

	/* Disable Double Buffer */
	offset = REG_TG_PATH_CFG;
	cur_val = readl_relaxed(dev->base + offset);
	cfg_val = cur_val | 0x100; /* clear TG_DB_LOAD_DIS */
	writel(cfg_val, dev->base + offset); // has double buffer
	wmb(); /* make sure committed */
	immediate_stream_off_log(dev, "TG_PATH_CFG", dev->base, dev->base_inner,
				 offset, cur_val, cfg_val);


	/* Disable MISC CTRL */
	offset = REG_CTL_MISC;
	cur_val = readl_relaxed(dev->base + offset);
	cfg_val = cur_val & ~CTL_DB_EN;
	writel_relaxed(cfg_val, dev->base + offset);
	wmb(); /* make sure committed */
	immediate_stream_off_log(dev, "CTL_MISC", dev->base, dev->base_inner,
				 offset, cur_val, cfg_val);

	/* Disable VF */
	offset = REG_TG_VF_CON;
	cur_val = readl_relaxed(dev->base + offset);
	cfg_val = cur_val & ~TG_VFDATA_EN;
	writel(cfg_val, dev->base + offset);
	wmb(); /* make sure committed */
	if (readx_poll_timeout(readl, dev->base_inner + offset,
			       chk_val, chk_val == cfg_val,
			       1 /* sleep, us */,
			       10000 /* timeout, us*/) < 0) {
		dev_info(dev->dev, "%s: wait vf off timeout: TG_VF_CON 0x%x\n",
			 __func__, chk_val);
		immediate_stream_off_log(dev, "TG_VF_CON", dev->base,
					 dev->base_inner, offset,
					 cur_val, cfg_val);
	} else {
		dev_dbg(dev->dev, "%s: VF OFF success\n", __func__);
	}

	/* Disable CMOS */
	offset = REG_TG_SEN_MODE;
	cur_val = readl_relaxed(dev->base + offset);
	cfg_val = cur_val & ~TG_SEN_MODE_CMOS_EN;
	writel(cfg_val, dev->base + offset);
	wmb(); /* make sure committed */
	immediate_stream_off_log(dev, "TG_SEN_MODE", dev->base, dev->base_inner,
				 offset, cur_val, cfg_val);

	reset_reg(dev);
	reset(dev);

	wmb(); /* make sure committed */

	/* Enable MISC CTRL */
	offset = REG_CTL_MISC;
	cur_val = readl_relaxed(dev->base + offset);
	cfg_val = cur_val | CTL_DB_EN;
	writel_relaxed(cfg_val, dev->base + offset);
	wmb(); /* make sure committed */
	immediate_stream_off_log(dev, "CTL_MISC", dev->base, dev->base_inner,
				 offset, cur_val, cfg_val);

	/* nable Double Buffer */
	offset = REG_TG_PATH_CFG;
	cur_val = readl_relaxed(dev->base + offset);
	cfg_val = cur_val & ~0x100;
	writel(cfg_val, dev->base + offset);
	wmb(); /* make sure committed */
	immediate_stream_off_log(dev, "TG_PATH_CFG", dev->base, dev->base_inner,
				 offset, cur_val, cfg_val);
}

void stream_on(struct mtk_raw_device *dev, int on)
{
	u32 val;
	u32 chk_val;
	u32 cfg_val;
	struct mtk_raw_pipeline *pipe;
	u32 fps_ratio = 1;
	int feature;

	/* K50: allocate EXTERNAL-TABLE DMA buffer in process context */
	if (on && p_ext_table && !rubens_ext_tbl_va)
		rubens_ext_tbl_init(dev);

	dev_dbg(dev->dev, "raw %d %s %d\n", dev->id, __func__, on);
	pipe = dev->pipeline;
	feature = pipe->feature_active;
	if (on) {
		if (!pipe->res_config.enable_hsf_raw) {
#if USINGSCQ
			val = readl_relaxed(dev->base + REG_TG_TIME_STAMP_CNT);
			val = (val == 0) ? 1 : val;
			fps_ratio = get_fps_ratio(dev);
			dev_info(dev->dev, "VF on - REG_TG_TIME_STAMP_CNT val:%d fps(30x):%d\n",
			val, fps_ratio);
			if (mtk_cam_feature_is_stagger(feature))
				writel_relaxed(SCQ_DEADLINE_MS * 3 * 1000 * SCQ_DEFAULT_CLK_RATE /
				(val * 2) / fps_ratio, dev->base + REG_SCQ_START_PERIOD);
			else
				writel_relaxed(SCQ_DEADLINE_MS * 1000 * SCQ_DEFAULT_CLK_RATE /
				(val * 2) / fps_ratio, dev->base + REG_SCQ_START_PERIOD);

			/* K50/rubens: upstream never enables the SCQ engine on this
			 * path (initialize() is dead code), so apply_cq() triggers
			 * but CQ_EN=0 / THR0 base=0 / INT6=0 and no descriptor ever
			 * lands (measured). Enable it here: SCQ_EN, THR0 in
			 * immediate mode, and the CQ-done interrupts.
			 */
			val = readl_relaxed(dev->base + REG_CQ_EN);
			writel_relaxed(val | SCQ_EN, dev->base + REG_CQ_EN);
			writel_relaxed(CQ_THR0_MODE_IMMEDIATE | CQ_THR0_EN,
				       dev->base + REG_CQ_THR0_CTL);
			writel_relaxed(CQ_THR0_MODE_IMMEDIATE | CQ_THR0_EN,
				       dev->base + REG_CQ_SUB_THR0_CTL);
			writel_relaxed(CAMCTL_CQ_THR0_DONE_ST,
				       dev->base + REG_CTL_RAW_INT6_EN);
			writel_relaxed(BIT(10), dev->base + REG_CTL_RAW_INT7_EN);
			wmb(); /* TBC */
#else
			writel_relaxed(CQ_THR0_MODE_CONTINUOUS | CQ_THR0_EN,
			       dev->base + REG_CQ_THR0_CTL);
			writel_relaxed(CQ_DB_EN | CQ_DB_LOAD_MODE,
			       dev->base + REG_CQ_EN);
			wmb(); /* TBC */
#endif

			mtk_cam_set_topdebug_rdyreq(dev->dev, dev->base, dev->yuv_base,
				TG_OVERRUN);
			dev->overrun_debug_dump_cnt = 0;
			enable_tg_db(dev, 0);
			enable_tg_db(dev, 1);
			toggle_db(dev);
			if (feature & MTK_CAM_FEATURE_TIMESHARE_MASK ||
				feature & MTK_CAM_FEATURE_OFFLINE_M2M_MASK) {
				dev_info(dev->dev, "[%s] M2M view finder disable\n", __func__);
			} else {
				val = readl_relaxed(dev->base + REG_TG_VF_CON);
				val |= TG_VFDATA_EN;
				writel_relaxed(val, dev->base + REG_TG_VF_CON);
				wmb(); /* TBC */
			}
		} else {
			ccu_stream_on(dev);
		}
		atomic_set(&dev->vf_en, 1);
		dev_dbg(dev->dev,
			"%s - CQ_EN:0x%x, CQ_THR0_CTL:0x%8x, TG_VF_CON:0x%8x, SCQ_START_PERIOD:%lld\n",
			__func__,
			readl_relaxed(dev->base + REG_CQ_EN),
			readl_relaxed(dev->base + REG_CQ_THR0_CTL),
			readl_relaxed(dev->base + REG_TG_VF_CON),
			readl_relaxed(dev->base + REG_SCQ_START_PERIOD));
	} else {
		dev_info(dev->dev, "VF off\n");
		atomic_set(&dev->vf_en, 0);

		writel_relaxed(~CQ_THR0_EN, dev->base + REG_CQ_THR0_CTL);
		wmb(); /* TBC */

		cfg_val = readl_relaxed(dev->base + REG_TG_PATH_CFG);
		cfg_val |= 0x100;
		writel(cfg_val, dev->base + REG_TG_PATH_CFG);

		val = readl_relaxed(dev->base + REG_TG_VF_CON);
		val &= ~TG_VFDATA_EN;
		writel(val, dev->base + REG_TG_VF_CON);

		cfg_val = readl_relaxed(dev->base + REG_TG_PATH_CFG);
		cfg_val &= ~0x100;
		writel(cfg_val, dev->base + REG_TG_PATH_CFG);

		//writel_relaxed(val, dev->base_inner + REG_CTL_EN);
		//writel_relaxed(val, dev->base_inner + REG_CTL_EN2);

		wmb(); /* make sure committed */

		if (readx_poll_timeout(readl, dev->base_inner + REG_TG_VF_CON,
				       chk_val, chk_val == val,
				       1 /* sleep, us */,
				       33000 /* timeout, us*/) < 0) {

			dev_info(dev->dev, "%s: wait vf off timeout: TG_VF_CON 0x%x\n",
				 __func__, chk_val);
		}

		reset_reg(dev);
	}
}

static int mtk_raw_required_freq_chk(int twin_en, int fps,
			int width, int height, int pixel_mode, int clk_frq)
{
	uint64_t require = 0, require_percent = 0;
	uint64_t capable = clk_frq;

	capable *= pixel_mode;

	require = width * (height + MTK_RAW_H_LATENCY) * fps;
	require_percent = require;
	do_div(require_percent, 100);

	switch (twin_en) {
	case 1:
		require += require_percent * MTK_RAW_W_OVERHEAD_2_RAW;
		break;
	case 2:
		require += require_percent * MTK_RAW_W_OVERHEAD_3_RAW;
		break;
	default:
		require += require_percent * MTK_RAW_W_OVERHEAD_SINGLE;
		break;
	}

	pr_info("%s: twin %d fps %d w %d h %d pxl_mode %d clk %d",
		__func__, twin_en, fps, width, height, pixel_mode, clk_frq);
	pr_info("%s: require %llu, capable %llu", __func__, require, capable);

	if (capable < require)
		return -1;

	return 0;
}

static int mtk_raw_linebuf_chk(bool b_twin, bool b_bin, bool b_frz, bool b_qbn,
			       bool b_cbn, int tg_x, int *frz_ratio)
{
	int input_x = tg_x;
	/* max line buffer check for frontal binning and resizer */
	if (b_twin) {
		if (input_x > CAM_TWIN_PROCESS_MAX_LINE_BUFFER)
			return LB_CHECK_TWIN;
		input_x = input_x >> 1;
	}
	if (b_cbn) {
		if (input_x > CAM_RAW_CBN_MAX_LINE_BUFFER)
			return LB_CHECK_CBN;
		input_x = input_x >> 1;
	}
	if (b_qbn) {
		if (input_x > CAM_RAW_QBND_MAX_LINE_BUFFER)
			return LB_CHECK_QBN;
		input_x = input_x >> 1;
	}
	if (b_bin) {
		if (input_x > CAM_RAW_BIN_MAX_LINE_BUFFER)
			return LB_CHECK_BIN;
		input_x = input_x >> 1;
	}
	if (input_x <= CAM_RAW_PROCESS_MAX_LINE_BUFFER) {
		return LB_CHECK_OK;
	} else if (b_frz) {
		if (input_x > CAM_RAW_FRZ_MAX_LINE_BUFFER)
			return LB_CHECK_FRZ;

		*frz_ratio = input_x * 100 /
			CAM_RAW_PROCESS_MAX_LINE_BUFFER;
		return LB_CHECK_OK;
	} else {
		return LB_CHECK_RAW;
	}
}

static int mtk_raw_pixelmode_calc(int rawpxl, int b_twin, bool b_bin,
				  bool b_frz, int min_ratio)
{
	int pixelmode = rawpxl;

	pixelmode = (b_twin == 2) ? pixelmode << 2 : pixelmode;
	pixelmode = (b_twin == 1) ? pixelmode << 1 : pixelmode;
	pixelmode = b_bin ? pixelmode << 1 : pixelmode;
	pixelmode = (b_frz && (min_ratio < FRZ_PXLMODE_THRES))
			? pixelmode << 1 : pixelmode;
	pixelmode = (pixelmode > TGO_MAX_PXLMODE) ?
		TGO_MAX_PXLMODE : pixelmode;

	return pixelmode;
}

static void mtk_raw_update_debug_param(struct mtk_cam_device *cam,
				       struct mtk_cam_resource_config *res,
				       int *clk_idx)
{
	struct mtk_camsys_dvfs *clk = &cam->camsys_ctrl.dvfs_info;

	/* skip if debug is not enabled */
	if (!debug_raw)
		return;

	dev_dbg(cam->dev, "%s:before:BIN/FRZ/HWN/CLK/pxl/pxl(seninf):", __func__);
	dev_dbg(cam->dev, "%d/%d(%d)/%d/%d/%d/%d, clk:%d\n",
		res->bin_enable, res->frz_enable, res->frz_ratio,
		res->raw_num_used, *clk_idx, res->tgo_pxl_mode,
		res->tgo_pxl_mode_before_raw, res->clk_target);

	if (debug_raw_num > 0) {
		dev_info(cam->dev, "DEBUG: force raw_num_used: %d\n",
			 debug_raw_num);
		res->raw_num_used = debug_raw_num;
	}

	if (debug_pixel_mode >= 0) {
		dev_info(cam->dev, "DEBUG: force debug_pixel_mode (log2): %d\n",
			 debug_pixel_mode);
		res->tgo_pxl_mode = debug_pixel_mode;
		res->tgo_pxl_mode_before_raw = debug_pixel_mode;
	}

	if (debug_clk_idx >= 0) {
		dev_info(cam->dev, "DEBUG: force debug_clk_idx: %d\n",
			 debug_clk_idx);
		*clk_idx = debug_clk_idx;
		res->clk_target = clk->clklv[debug_clk_idx];
	}

	dev_dbg(cam->dev,
		"%s:after:BIN/FRZ/HWN/CLK/pxl/pxl(seninf)=%d/%d(%d)/%d/%d/%d/%d, clk:%d\n",
		__func__, res->bin_enable, res->frz_enable, res->frz_ratio,
		res->raw_num_used, *clk_idx, res->tgo_pxl_mode,
		res->tgo_pxl_mode_before_raw, res->clk_target);

}

static bool is_cbn_en(int bin_flag)
{
	switch (bin_flag) {
	case CBN_2X2_ON:
	case CBN_3X3_ON:
	case CBN_4X4_ON:
		return true;
	default:
		return false;
	}
}

bool mtk_raw_resource_calc(struct mtk_cam_device *cam,
			   struct mtk_cam_resource_config *res,
			   s64 pixel_rate, int res_plan, int fps,
			   int in_w, int in_h, int *out_w, int *out_h)
{
	struct mtk_camsys_dvfs *clk = &cam->camsys_ctrl.dvfs_info;
	u64 eq_throughput = clk->clklv[0];
	int res_step_type = 0;
	int tgo_pxl_mode = 1;
	int tgo_pxl_mode_before_raw = 1;
	int pixel_mode[MTK_CAMSYS_RES_STEP_NUM] = {0};
	int bin_temp = 0, frz_temp = 0, hwn_temp = 0;
	int bin_en = 0, frz_en = 0, twin_en = 0, clk_cur = 0;
	int idx = 0, clk_res = 0, idx_res = 0;
	bool res_found = false;
	int lb_chk_res = -1;
	int required_freq_chk_res = -1;
	int frz_ratio = 100;
	int p;
	bool find_max = 0;

	res->res_plan = res_plan;
	res->pixel_rate = pixel_rate;
	/* test pattern */
	if (res->pixel_rate == 0)
		res->pixel_rate = 450 * MHz;
	if (res->raw_feature & MTK_CAM_FEATURE_TIMESHARE_MASK)
		res->hwn_limit_max  = 1;
	dev_dbg(cam->dev,
		"[Res] PR = %lld, w/h=%d/%d HWN(%d)/BIN(%d)/FRZ(%d),Plan:%d\n",
		res->pixel_rate, in_w, in_h,
		res->hwn_limit_max, res->bin_limit, res->frz_limit, res->res_plan);
	memcpy(res->res_strategy, raw_resource_strategy_plan + res->res_plan,
	       MTK_CAMSYS_RES_STEP_NUM * sizeof(int));
	res->bin_enable = 0;
	res->raw_num_used = 1;
	res->frz_enable = 0;
	res->frz_ratio = frz_ratio;
	for (idx = 0; idx < MTK_CAMSYS_RES_STEP_NUM ; idx++) {
		res_step_type = res->res_strategy[idx] & MTK_CAMSYS_RES_IDXMASK;
		switch (res_step_type) {
		case MTK_CAMSYS_RES_BIN_TAG:
			bin_temp = res->res_strategy[idx] - E_RES_BIN_S;
			if (bin_temp <= res->bin_limit)
				bin_en = bin_temp;
			if (bin_en && frz_en)
				frz_en = 0;
			break;
		case MTK_CAMSYS_RES_FRZ_TAG:
			frz_temp = res->res_strategy[idx] - E_RES_FRZ_S;
			if (res->frz_limit < 100)
				frz_en = frz_temp;
			break;
		case MTK_CAMSYS_RES_HWN_TAG:
			hwn_temp = res->res_strategy[idx] - E_RES_HWN_S;
			if (hwn_temp + 1 <= res->hwn_limit_max)
				twin_en = hwn_temp;
			break;
		case MTK_CAMSYS_RES_CLK_TAG:
			clk_cur = res->res_strategy[idx] - E_RES_CLK_S;
			break;
		default:
			break;
		}

		/* 1 for force bin on */
		if (res->bin_limit >= 1)
			bin_en = 1;

		if (res->hwn_limit_min > 1)
			twin_en = 1;

		/* K50 bring-up: rubens has a single raw device, so twin (hwn) mode
		 * is impossible - clamping here keeps raw_num_used == 1.
		 */
		if (k50_single_raw)
			twin_en = 0;

		/* max line buffer check*/
		lb_chk_res = mtk_raw_linebuf_chk(twin_en, res->bin_limit & BIN_ON,
						 frz_en, res->bin_limit & QBND_ON,
						 is_cbn_en(res->bin_limit),
						 in_w, &frz_ratio);
		/* frz ratio*/
		if (res_step_type == MTK_CAMSYS_RES_FRZ_TAG) {
			if (eq_throughput > res->pixel_rate &&
			    lb_chk_res == LB_CHECK_OK)
				res->frz_ratio = frz_ratio;
			else
				res->frz_ratio =
					res->frz_limit < FRZ_PXLMODE_THRES
					? res->frz_limit : FRZ_PXLMODE_THRES;
		}
		if (res->raw_feature & MTK_CAM_FEATURE_TIMESHARE_MASK ||
			res->hw_mode == HW_MODE_DIRECT_COUPLED) {
			if (res->raw_feature & MTK_CAM_FEATURE_TIMESHARE_MASK)
				find_max = true;

			tgo_pxl_mode = mtk_raw_pixelmode_calc(MTK_CAMSYS_PROC_DEFAULT_PIXELMODE,
				twin_en, bin_en, frz_en, res->frz_ratio);
			pixel_mode[idx] = tgo_pxl_mode;

			required_freq_chk_res = mtk_raw_required_freq_chk(
				twin_en, fps, in_w, in_h, tgo_pxl_mode, clk->clklv[clk_cur]);

			if ((lb_chk_res == LB_CHECK_OK) &&
				(find_max || res_found == false) &&
				(required_freq_chk_res == 0)) {
				res->bin_enable = bin_en;
				res->frz_enable = frz_en;
				res->raw_num_used = twin_en + 1;
				clk_res = clk_cur;
				idx_res = idx;
				res->clk_target = clk->clklv[clk_res];
				res_found = true;
			}
		} else {
			/*try 1-pixel mode first*/
			for (p = 1; p <= MTK_CAMSYS_PROC_DEFAULT_PIXELMODE; p++) {
				tgo_pxl_mode = mtk_raw_pixelmode_calc(p, twin_en, bin_en, frz_en,
								      res->frz_ratio);
				/**
				 * isp throughput along resource strategy
				 * (compared with pixel rate)
				 */
				pixel_mode[idx] = tgo_pxl_mode;
				eq_throughput = ((u64)tgo_pxl_mode) * clk->clklv[clk_cur];
				if (eq_throughput > res->pixel_rate &&
				    lb_chk_res == LB_CHECK_OK) {
					if (!res_found) {
						res->bin_enable = bin_en;
						res->frz_enable = frz_en;
						res->raw_num_used = twin_en + 1;
						clk_res = clk_cur;
						idx_res = idx;
						res->clk_target = clk->clklv[clk_res];
						res_found = true;
						break;
					}
				}
			}
		}
		dev_dbg(cam->dev, "Res-%d B/F/H/C=%d/%d/%d/%d -> %d/%d/%d/%d (%d)(%d):%10llu\n",
			idx, bin_temp, frz_temp, hwn_temp, clk_cur, bin_en,
			frz_en, twin_en, clk_cur, lb_chk_res, pixel_mode[idx],
			eq_throughput);
	}

	/* K50 bring-up: single raw device - never report twin usage */
	if (k50_single_raw)
		res->raw_num_used = 1;

	tgo_pxl_mode = pixel_mode[idx_res];
	res->tgo_pxl_mode = mtk_pixelmode_val(tgo_pxl_mode);

	tgo_pxl_mode_before_raw = (res->hw_mode == HW_MODE_DIRECT_COUPLED) ?
		DC_DEFAULT_CAMSV_PIXELMODE : tgo_pxl_mode;
	res->tgo_pxl_mode_before_raw = mtk_pixelmode_val(tgo_pxl_mode_before_raw);

	mtk_raw_update_debug_param(cam, res, &clk_res);

	eq_throughput = ((u64)(1 << res->tgo_pxl_mode)) * res->clk_target;
	if (res_found) {
		dev_info(cam->dev, "Res-end:%d BIN/FRZ/HWN/CLK/pxl/pxl(seninf):", idx_res);
		dev_info(cam->dev,
			"Res-end:%d %d/%d(%d)/%d/%d/%d/%d:%10llu, clk:%d\n",
			idx_res, res->bin_enable, res->frz_enable, res->frz_ratio,
			res->raw_num_used, clk_res, res->tgo_pxl_mode,
			res->tgo_pxl_mode_before_raw, eq_throughput, res->clk_target);
	} else {
		dev_dbg(cam->dev, "[%s] Error resource result; use %dMhz\n",
			__func__, clk->clklv[clk_cur]);
		res->clk_target = clk->clklv[clk_cur];
	}
	if (res->bin_enable) {
		*out_w = in_w >> 1;
		*out_h = in_h >> 1;
	} else if (res->frz_enable) {
		*out_w = in_w * res->frz_ratio / 100;
		*out_h = in_h * res->frz_ratio / 100;
	} else {
		*out_w = in_w;
		*out_h = in_h;
	}

	return res_found;
}

static void raw_irq_handle_tg_grab_err(struct mtk_raw_device *raw_dev,
				       int dequeued_frame_seq_no);
static void raw_irq_handle_dma_err(struct mtk_raw_device *raw_dev,
				       int dequeued_frame_seq_no);
static void raw_irq_handle_tg_overrun_err(struct mtk_raw_device *raw_dev,
					  int dequeued_frame_seq_no);
static void raw_handle_error(struct mtk_raw_device *raw_dev,
			     struct mtk_camsys_irq_info *data)
{
	int err_status = data->e.err_status;
	int frame_idx_inner = data->frame_idx_inner;

	/* Show DMA errors in detail */
	if (err_status & DMA_ERR_ST) {

		/*
		 * mtk_cam_dump_topdebug_rdyreq(dev,
		 *                              raw_dev->base, raw_dev->yuv_base);
		 */

		raw_irq_handle_dma_err(raw_dev, frame_idx_inner);

		/*
		 * mtk_cam_dump_req_rdy_status(raw_dev->dev, raw_dev->base,
		 *		    raw_dev->yuv_base);
		 */

		/*
		 * mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->base + CAMDMATOP_BASE,
		 *                        "IMGO_R1",
		 *                        dbg_IMGO_R1, ARRAY_SIZE(dbg_IMGO_R1));
		 */
	}
	/* Show TG register for more error detail*/
	if (err_status & TG_GBERR_ST)
		raw_irq_handle_tg_grab_err(raw_dev, frame_idx_inner);

	if (err_status & TG_OVRUN_ST) {
		if (raw_dev->overrun_debug_dump_cnt < 4) {
			mtk_cam_dump_topdebug_rdyreq(raw_dev->dev,
				raw_dev->base, raw_dev->yuv_base);
			raw_dev->overrun_debug_dump_cnt++;
		} else {
			dev_dbg(raw_dev->dev, "%s: TG_OVRUN_ST repeated skip dump raw_id:%d\n",
				__func__, raw_dev->id);
		}
		raw_irq_handle_tg_overrun_err(raw_dev, frame_idx_inner);
	}
}

static bool is_sub_sample_sensor_timing(struct mtk_raw_device *dev)
{
	return dev->cur_vsync_idx >= dev->set_sensor_idx;
}

/*
 * RUBENS: the RAW interrupt enables are programmed from libccd's CQ at
 * stream-on and are never cleared by the kernel.  If the pipe is torn down
 * while the sensor keeps streaming, VS/SOF re-assert forever: the handler
 * bails at "raw pipeline is disabled", returns IRQ_HANDLED without masking
 * anything, and the line storms ("mtk_irq_raw: N callbacks suppressed")
 * until the CPUs soft-lock and the watchdog resets the box.  Mask the RAW
 * interrupts once the disabled-pipe path has clearly become a storm (this
 * threshold is never reached during a normal run).
 */
static void rubens_raw_mask_on_teardown(struct mtk_raw_device *raw_dev)
{
	static atomic_t storm = ATOMIC_INIT(0);
	static DEFINE_RATELIMIT_STATE(_rs, 5 * HZ, 1);
	u32 en;

	if (atomic_inc_return(&storm) < 100)
		return;

	en = readl_relaxed(raw_dev->base + REG_CTL_RAW_INT_EN);
	writel_relaxed(0, raw_dev->base + REG_CTL_RAW_INT_EN);
	atomic_set(&storm, 0);

	if (__ratelimit(&_rs))
		dev_info(raw_dev->dev,
			"pipeline down, masked RAW INT_EN(0x%x)\n", en);
}

/* K50 (12-12): count SOF at the IRQ entry, before any gating in the frame
 * path.  This is the only way to tell whether the sensor really delivers SOF
 * at ~13/s (the sensor is the bottleneck) or at ~30/s while the driver's frame
 * path throws the rest away (the driver is the bottleneck).  The two call for
 * completely different fixes, so measure instead of assuming.
 */
static int p_sof_rate = 0;
module_param(p_sof_rate, int, 0644);
MODULE_PARM_DESC(p_sof_rate, "K50: report the true IRQ-entry SOF rate");
static atomic_t rubens_sof_in_cnt = ATOMIC_INIT(0);
static unsigned long rubens_sof_in_t0;

/* K50 (12-13): force REG_CTL_RAW_INT_EN from the STREAMON ioctl path.  Every
 * other writer lives in the CQ-apply chain, and that chain itself needs the
 * SOF interrupt: after a stream stop the register reads 0 and nothing re-arms
 * it, so a second open delivers no frames at all (measured 0/1000).
 */
/* K50 (12-14): a lighter recovery than stream_off/on for a stalled pipe.
 * rubens_raw_int_en_force() already re-programs INT_EN, SCQ, the CAMCTL head
 * and the CQ base - exactly the state we found missing on a re-open - so a
 * stall can be kicked by re-running it instead of tearing the stream down.
 */
void rubens_raw_int_en_force(struct mtk_raw_device *dev);

void rubens_raw_kick(struct mtk_raw_device *dev)
{
	rubens_raw_int_en_force(dev);
	pr_info("K50-KICK re-programmed the pipe\n");
}

void rubens_raw_int_en_force(struct mtk_raw_device *dev)
{
	u32 ien = VS_INT_ST | SOF_INT_ST | TG_VS_INT_ORG_ST |
		  HW_PASS1_DON_ST | SW_PASS1_DON_ST |
		  DCIF_SOF_INT_EN | DCIF_SUB_SOF_INT_EN;

	writel_relaxed(ien, dev->base + REG_CTL_RAW_INT_EN);
	writel_relaxed(ien, dev->base_inner + REG_CTL_RAW_INT_EN);

	/* The CAMCTL head must be identical on every stream, but MOD6_EN was
	 * measured drifting from 0x08 to 0x00078008 between the first and the
	 * second open (extra bits 15..18) - the only register that differed when
	 * a re-opened stream delivered nothing.  Re-assert the whole head. */
	writel_relaxed(p_ctl_en_raw ? (u32)p_ctl_en_raw :
		       (p_imgo ? (u32)p_imgo_ctl_en : (u32)p_ctl_en),
		       dev->base + 0x000);
	writel_relaxed((u32)p_en2, dev->base + 0x004);
	writel_relaxed((u32)p_head2, dev->base + 0x008);
	writel_relaxed(0, dev->base + 0x00c);
	writel_relaxed((u32)p_mod5, dev->base + 0x010);
	writel_relaxed((u32)p_mod6, dev->base + 0x014);

	/* Same class of bug as INT_EN/MOD6 above: vf_en is cleared on stop and
	 * only re-armed from a path a re-opened stream never reaches, so every
	 * SOF is dropped ("skip sof event when vf off", measured 54x during a
	 * failed second open) and nothing ever starts a frame. */
	if (p_vf_en && atomic_read(&dev->vf_en) == 0) {
		atomic_set(&dev->vf_en, 1);
		dev_info(dev->dev, "RUBENS-VFEN streamon: vf_en=1\n");
	}

	/* And CQ_THR0_CTL: teardown writes ~CQ_THR0_EN here, so a re-opened
	 * stream leaves the CQ thread disabled and no descriptor is ever
	 * fetched.  Re-enable it the same way stream_on() does. */
	writel_relaxed(CQ_THR0_MODE_IMMEDIATE | CQ_THR0_EN,
		       dev->base + REG_CQ_THR0_CTL);
	writel_relaxed(CQ_THR0_MODE_IMMEDIATE | CQ_THR0_EN,
		       dev->base + REG_CQ_SUB_THR0_CTL);

	/* The SCQ start period is normally programmed by apply_cq(), which only
	 * runs once a frame is under way - and a re-opened stream never gets
	 * there because nothing re-arms the engine.  Program it here as well so
	 * the CQ engine can start on its own. */
	{
		u32 tstamp = readl_relaxed(dev->base + REG_TG_TIME_STAMP_CNT);
		u32 cq_en = readl_relaxed(dev->base + REG_CQ_EN);
		u32 period;

		if (tstamp == 0)
			tstamp = 1;
		period = SCQ_DEADLINE_MS * 1000 * SCQ_DEFAULT_CLK_RATE /
			 (tstamp * 2);
		writel_relaxed(period, dev->base + REG_SCQ_START_PERIOD);
		writel_relaxed(cq_en | SCQ_EN, dev->base + REG_CQ_EN);
	}

	/* The CQ base address is only written from apply_cq(), which runs after a
	 * frame is composed - so a re-opened stream is left pointing at the stale
	 * value from stream-off (measured: 0x00000003, not a valid DMA address)
	 * and the CQ engine never issues a single instruction.  Restore the last
	 * descriptor we know the engine accepted. */
	if (rubens_last_cq_main) {
		writel_relaxed(dmaaddr_lsb(rubens_last_cq_main),
			       dev->base + REG_CQ_THR0_BASEADDR);
		writel_relaxed(dmaaddr_msb(rubens_last_cq_main),
			       dev->base + REG_CQ_THR0_BASEADDR_MSB);
	}

	dev_info(dev->dev,
		 "RUBENS-INTFORCE ien=0x%x readback=0x%x scqperiod=0x%x cqen=0x%x\n",
		 ien, readl_relaxed(dev->base + REG_CTL_RAW_INT_EN),
		 readl_relaxed(dev->base + REG_SCQ_START_PERIOD),
		 readl_relaxed(dev->base + REG_CQ_EN));
}
EXPORT_SYMBOL(rubens_raw_int_en_force);

static irqreturn_t mtk_irq_raw(int irq, void *data)
{
	struct mtk_raw_device *raw_dev = (struct mtk_raw_device *)data;
	struct device *dev = raw_dev->dev;
	struct mtk_camsys_irq_info irq_info;
	unsigned int frame_idx, frame_idx_inner, fbc_fho_ctl2;
	unsigned int irq_status, err_status, dmao_done_status, dmai_done_status;
	unsigned int drop_status, dma_ofl_status, cq_done_status, cq2_done_status;
	bool wake_thread = 0;

	irq_status	 = readl_relaxed(raw_dev->base + REG_CTL_RAW_INT_STAT);
	dmao_done_status = readl_relaxed(raw_dev->base + REG_CTL_RAW_INT2_STAT);
	dmai_done_status = readl_relaxed(raw_dev->base + REG_CTL_RAW_INT3_STAT);
	drop_status	 = readl_relaxed(raw_dev->base + REG_CTL_RAW_INT4_STAT);
	dma_ofl_status	 = readl_relaxed(raw_dev->base + REG_CTL_RAW_INT5_STAT);
	cq_done_status	 = readl_relaxed(raw_dev->base + REG_CTL_RAW_INT6_STAT);
	cq2_done_status	 = readl_relaxed(raw_dev->base + REG_CTL_RAW_INT7_STAT);
	{
	static atomic_t _is_n = ATOMIC_INIT(0);

	if (!(atomic_inc_return(&_is_n) % 60))
		dev_info(raw_dev->dev,
			 "RUBENS-INTST n=%d stat=%#x err=%#x dmao=%#x cq=%#x\n",
			 atomic_read(&_is_n), irq_status, err_status,
			 dmao_done_status, cq_done_status);
	}

	if (p_sof_rate && (irq_status & SOF_INT_ST)) {
		unsigned int n = atomic_inc_return(&rubens_sof_in_cnt);

		if ((n % 30) == 1) {
			unsigned long now = jiffies;

			if (rubens_sof_in_t0) {
				unsigned long dt = now - rubens_sof_in_t0;

				{
					extern atomic_t rubens_c_fstart,
							rubens_c_fifo_drop;

					dev_info(raw_dev->dev,
						 "RUBENS-SOFRATE irq_sof=%u fstart=%d fifodrop=%d dt_ms=%lu\n",
						 n, atomic_read(&rubens_c_fstart),
						 atomic_read(&rubens_c_fifo_drop),
						 jiffies_to_msecs(dt));
				}
			}
			rubens_sof_in_t0 = now;
		}
	}

	/*
	 * RUBENS: the RAW gets only VSYNC and never a SOF, while the MRAW on the
	 * same sensor gets ~889 SOFs.  With p_kcq=0 the kernel does not program
	 * RAW_INT_EN (mtk_cam_compose_raw_cq is only the CCD fallback), so the
	 * enable comes from libccd's CQ.  Log it once so we can see whether
	 * SOF (bit 8) is actually enabled for this pipe.
	 */
	{
		u32 en = readl_relaxed(raw_dev->base + REG_CTL_RAW_INT_EN);

		/* ratelimited, NOT a one-shot: a static counter persists for the
		 * life of the boot and cannot be re-armed by `dmesg -C`, which
		 * silently made this log useless in rounds 55/56. */
		dev_info_ratelimited(dev,
			 "RUBENS-RAWEN INT_EN=0x%x INT_STAT=0x%x SOF_EN=%d VS_EN=%d\n",
			 en, irq_status,
			 !!(en & SOF_INT_ST), !!(en & VS_INT_ST));
	}

	frame_idx	= readl_relaxed(raw_dev->base + REG_FRAME_SEQ_NUM);
	frame_idx_inner	= readl_relaxed(raw_dev->base_inner + REG_FRAME_SEQ_NUM);

	fbc_fho_ctl2 =
		readl_relaxed(REG_FBC_CTL2(raw_dev->base + FBC_R1A_BASE, 1));

	err_status = irq_status & INT_ST_MASK_CAM_ERR;

	/* Round 22 heartbeat: round 21 showed the RUBENS-RAWEN ratelimit print
	 * stop ~5 s after streamon while the TG kept counting frames, and we
	 * could not tell whether the hardware kept asserting the line.  One
	 * line every 64 hard irqs answers that without flooding. */
	{
		static unsigned int rubens_irq_cnt;

		rubens_irq_cnt++;
		if ((rubens_irq_cnt & 0x3f) == 1)
			dev_info(dev,
				 "RUBENS-IRQCNT n=%u stat=%08x cq6=%08x frm=%u/%u m5rq=%08x m5rd=%08x m6rq=%08x m6rd=%08x int2=%08x int3=%08x tgpx=%u tgst=%08x\n",
				 rubens_irq_cnt, irq_status, cq_done_status,
				 frame_idx, frame_idx_inner,
				 readl_relaxed(raw_dev->base +
					       REG_CTL_RAW_MOD5_REQ_STAT),
				 readl_relaxed(raw_dev->base +
					       REG_CTL_RAW_MOD5_RDY_STAT),
				 readl_relaxed(raw_dev->base +
					       REG_CTL_RAW_MOD6_REQ_STAT),
				 readl_relaxed(raw_dev->base +
					       REG_CTL_RAW_MOD6_RDY_STAT),
				 dmao_done_status, dmai_done_status,
				 readl_relaxed(raw_dev->base + REG_TG_FRMSIZE_ST) & 0xffff,
				 readl_relaxed(raw_dev->base + REG_TG_INTER_ST));
	}

	if (unlikely(debug_raw))
		dev_dbg(dev,
			"INT:0x%x(err:0x%x) 2~7 0x%x/0x%x/0x%x/0x%x/0x%x/0x%x (in:%d)\n",
			irq_status, err_status,
			dmao_done_status, dmai_done_status, drop_status,
			dma_ofl_status, cq_done_status, cq2_done_status,
			frame_idx_inner);

	if (unlikely(!raw_dev->pipeline || !raw_dev->pipeline->enabled_raw)) {
		dev_dbg(dev, "%s: %i: raw pipeline is disabled\n",
			__func__, raw_dev->id);
		rubens_raw_mask_on_teardown(raw_dev);
		goto ctx_not_found;
	}

	/* SRT err interrupt */
	if (irq_status & P1_DONE_OVER_SOF_INT_ST)
		dev_dbg(dev, "P1_DONE_OVER_SOF_INT_ST");

	irq_info.irq_type = 0;
	irq_info.ts_ns = ktime_get_boottime_ns();
	irq_info.frame_idx = frame_idx;
	irq_info.frame_idx_inner = frame_idx_inner;

	/* CQ done */
	if (cq_done_status & CAMCTL_CQ_THR0_DONE_ST) {
		irq_info.irq_type |= 1 << CAMSYS_IRQ_SETTING_DONE;
		if (p_cqd_clr)
			writel(CAMCTL_CQ_THR0_DONE_ST,
			       raw_dev->base + REG_CTL_RAW_INT6_STAT);
		/*
		 * CCD mode: the composed table has just executed and written the
		 * window registers from the (zeroed) tuning blob.  Re-apply the
		 * kernel's curated table now, so the statistics DMAs have real
		 * windows for this frame.  The CAMCTL head is deliberately not
		 * touched here - the harness patches MOD6_EN (ULC) inside the
		 * table itself, and writing the head at CQ-done was shown to
		 * break frame completion.
		 */
		if (!p_kcq && p_armstat)
			rubens_stats_arm(raw_dev);
	}
	/* DMAO done, only for AFO */
	if (dmao_done_status & AFO_DONE_ST) {
		irq_info.irq_type |= 1 << CAMSYS_IRQ_AFO_DONE;
		/* enable AFO_DONE_EN at backend manually */
	}

	/* Frame skipped */
	if (irq_status & P1_SKIP_FRAME_INT_ST)
		irq_info.irq_type |= 1 << CAMSYS_IRQ_FRAME_SKIPPED;

	/*
	 * Frame done.  The vendor (and this port) only decoded SW_PASS1_DON_ST,
	 * but the per-frame SUB table programs INT_EN = 0x044fffc1 which enables
	 * SW (bit22) and masks HW (bit20).  With the ISP modules enabled the
	 * hardware raises HW_PASS1_DON; accept either so the frame is delivered.
	 */
	if (irq_status & (SW_PASS1_DON_ST | HW_PASS1_DON_ST)) {
		irq_info.irq_type |= 1 << CAMSYS_IRQ_FRAME_DONE;
		raw_dev->overrun_debug_dump_cnt = 0;
	} else if (p_sof_done && (irq_status & SOF_INT_ST) &&
		   raw_dev->sof_count > 2) {
		/* see p_sof_done */
		irq_info.irq_type |= 1 << CAMSYS_IRQ_FRAME_DONE;
		raw_dev->overrun_debug_dump_cnt = 0;
	}
	/*
	 * K50: this hardware never latches CAMCTL_CQ_THR0_DONE_ST, so
	 * CAMSYS_IRQ_SETTING_DONE is never raised and the camsys request state
	 * machine stops advancing (observed: the composer stopped after 4
	 * requests while the TG kept completing the *same* request forever,
	 * "irq_type 8, req:4/4" at 15 fps).  The CQ obviously did execute -
	 * pixel data is landing - so synthesise one SETTING_DONE per completed
	 * frame to keep the state machine in step with the hardware.
	 */
	if (p_synth_setdone &&
	    (irq_info.irq_type & (1 << CAMSYS_IRQ_FRAME_DONE)) &&
	    !(irq_info.irq_type & (1 << CAMSYS_IRQ_SETTING_DONE))) {
		irq_info.irq_type |= 1 << CAMSYS_IRQ_SETTING_DONE;
		if (p_synth_dbg)
			dev_info(dev, "RUBENS-SYNTH setdone frame=%u req=%u\n",
				 frame_idx, raw_dev->sof_count);
	}
	/* Frame start */
	if (irq_status & SOF_INT_ST || irq_status & DCIF_SUB_SOF_INT_EN) {
		irq_info.irq_type |= 1 << CAMSYS_IRQ_FRAME_START;

		raw_dev->sof_count++;
		raw_dev->cur_vsync_idx = 0;
		raw_dev->last_sof_time_ns = irq_info.ts_ns;
		irq_info.write_cnt = ((fbc_fho_ctl2 & WCNT_BIT_MASK) >> 8) - 1;
		irq_info.fbc_cnt = (fbc_fho_ctl2 & CNT_BIT_MASK) >> 16;
	}

	/* DCIF main sof */
	if (irq_status & DCIF_SOF_INT_EN)
		irq_info.irq_type |= 1 << CAMSYS_IRQ_FRAME_START_DCIF_MAIN;

	/* Vsync interrupt */
	if (irq_status & VS_INT_ST)
		raw_dev->vsync_count++;

	if (raw_dev->sub_sensor_ctrl_en && irq_status & TG_VS_INT_ORG_ST
	    && raw_dev->cur_vsync_idx >= 0) {
		if (is_sub_sample_sensor_timing(raw_dev)) {
			raw_dev->cur_vsync_idx = -1;
			irq_info.irq_type |= 1 << CAMSYS_IRQ_SUBSAMPLE_SENSOR_SET;
		}
		++raw_dev->cur_vsync_idx;
	}

	{
		static int n;

		if (p_sofdump && n < 14) {
			n++;
			dev_info(raw_dev->dev,
				 "RUBENS-IRQ[%d] type=0x%x slave=%d sof=%d vsync=%d\n",
				 n, irq_info.irq_type, raw_dev->is_slave,
				 raw_dev->sof_count, raw_dev->vsync_count);
		}
	}
	if (irq_info.irq_type && !raw_dev->is_slave) {
		if (p_pll_dump && !p_pll_dump_done) {
			p_pll_dump_done = 1;
			pr_info("RUBENS-PLL: use debugfs /sys/kernel/debug/mtk_cam_dbg/pll_status instead\n");
		}
		/* K50 (12-12): a failed push means the FIFO is FULL, i.e. there is
		 * a backlog waiting to be drained - and that is exactly when the
		 * thread must run.  The old code woke the thread only on a
		 * successful push, so once the FIFO filled up nothing woke the
		 * consumer: it slept, the FIFO stayed full, and every further SOF
		 * was dropped (measured: irq_sof 30/s, fstart 5/s, fifodrop 30/s).
		 */
		if (push_msgfifo(raw_dev, &irq_info) == 0 ||
		    kfifo_len(&raw_dev->msg_fifo) >= sizeof(irq_info))
			wake_thread = 1;
	}

	/* Check ISP error status */
	if (unlikely(err_status)) {
		struct mtk_camsys_irq_info err_info;

		err_info.irq_type = 1 << CAMSYS_IRQ_ERROR;
		err_info.ts_ns = irq_info.ts_ns;
		err_info.frame_idx = irq_info.frame_idx;
		err_info.frame_idx_inner = irq_info.frame_idx_inner;
		err_info.e.err_status = err_status;

		if (push_msgfifo(raw_dev, &err_info) == 0)
			wake_thread = 1;
	}

	/* enable to debug fbc related */
	if (debug_raw && debug_dump_fbc && (irq_status & SOF_INT_ST))
		mtk_cam_raw_dump_fbc(raw_dev->dev, raw_dev->base, raw_dev->yuv_base);

	/* trace */
	if (irq_status || dmao_done_status || dmai_done_status)
		MTK_CAM_TRACE(HW_IRQ,
			      "%s: irq=0x%08x dmao=0x%08x dmai=0x%08x has_err=%d",
			      dev_name(dev),
			      irq_status, dmao_done_status, dmai_done_status,
			      !!err_status);

	if (MTK_CAM_TRACE_ENABLED(FBC) && (irq_status & TG_VS_INT_ORG_ST)) {
#ifdef DUMP_FBC_SEL_OUTER
		MTK_CAM_TRACE(FBC, "frame %d FBC_SEL 0x% 8x/0x% 8x (outer)",
			irq_info.frame_idx_inner,
			readl_relaxed(raw_dev->base + REG_CAMCTL_FBC_SEL),
			readl_relaxed(raw_dev->yuv_base + REG_CAMCTL_FBC_SEL));
#endif
		mtk_cam_raw_dump_fbc(raw_dev->dev, raw_dev->base, raw_dev->yuv_base);
	}

	if (drop_status)
		MTK_CAM_TRACE(HW_IRQ, "%s: drop=0x%08x",
			      dev_name(dev), drop_status);

	if (cq_done_status || cq2_done_status)
		MTK_CAM_TRACE(HW_IRQ, "%s: cq=0x%08x 0x%08x",
			      dev_name(dev), cq_done_status, cq2_done_status);

ctx_not_found:

	return wake_thread ? IRQ_WAKE_THREAD : IRQ_HANDLED;
}

/* Probe the IMGO capture buffer through the IOMMU to check whether pixel data
 * actually lands (the vb2 node can still report 0 bytes while the hardware
 * writes). Reads the first 4 KB of the buffer the IMGO BASE register points
 * at.
 */
static void rubens_imgo_probe(struct mtk_raw_device *dev, char *out, size_t len)
{
	struct iommu_domain *domain = iommu_get_domain_for_dev(dev->dev);
	u32 lo = readl_relaxed(dev->base + 0x4880);
	u32 hi = readl_relaxed(dev->base + 0x4884) & 0xf;
	dma_addr_t iova = ((dma_addr_t)hi << 32) | lo;
	phys_addr_t pa;
	u32 *p;
	int i, nz = 0;
	u32 csum = 0;

	if (!domain || !iova) {
		snprintf(out, len, "iova=%pad domain=%d", &iova, !!domain);
		return;
	}
	pa = iommu_iova_to_phys(domain, iova);
	if (!pa) {
		snprintf(out, len, "iova=%pad pa=0", &iova);
		return;
	}
	p = phys_to_virt(pa);
	for (i = 0; i < 4096; i++) {
		if (p[i])
			nz++;
		csum += p[i];
	}
	snprintf(out, len,
		 "pa=%pa w0=%08x/%08x/%08x/%08x nz=%d/4096 csum=%08x",
		 &pa, p[0], p[1], p[2], p[3], nz, csum);
}

/* Probe the CAM_YUV ORIDMA target through the IOMMU: is the image actually
 * landing in the buffer the YUVO_R1 BASE register points at?
 */
static void rubens_yuv_probe_data(struct mtk_raw_device *dev, char *out, size_t len)
{
	struct iommu_domain *domain = iommu_get_domain_for_dev(dev->dev);
	u32 lo = readl_relaxed(dev->yuv_base + 0x4200);
	u32 hi = readl_relaxed(dev->yuv_base + 0x4204) & 0xf;
	dma_addr_t iova = ((dma_addr_t)hi << 32) | lo;
	phys_addr_t pa;
	u32 *p;
	int i, nz = 0;
	u32 csum = 0;

	if (!domain || !iova) {
		snprintf(out, len, "iova=%pad dom=%d", &iova, !!domain);
		return;
	}
	pa = iommu_iova_to_phys(domain, iova);
	if (!pa) {
		snprintf(out, len, "iova=%pad pa=0", &iova);
		return;
	}
	p = phys_to_virt(pa);
	for (i = 0; i < 4096; i++) {
		if (p[i])
			nz++;
		csum += p[i];
	}
	snprintf(out, len, "iova=%pad w0=%08x/%08x/%08x/%08x nz=%d/4096 csum=%08x",
		 &iova, p[0], p[1], p[2], p[3], nz, csum);
}

/* Dump every CAM_YUV ORIDMA channel (base/msb/xsize/ysize/err) so a wrong or
 * stale output base is visible mid-stream. Used while debugging CAM_YUV. */
static void rubens_yuv_probe_regs(struct mtk_raw_device *dev, char *out, size_t len)
{
	int i, n = 0;

	for (i = 0; i < ARRAY_SIZE(rubens_yuv_out) && n < len; i++) {
		u32 off = rubens_yuv_out[i];

		n += scnprintf(out + n, len - n,
			       "%04x:%08x/%x %x/%x e%x | ",
			       off,
			       readl_relaxed(dev->yuv_base + off),
			       readl_relaxed(dev->yuv_base + off + 4) & 0xf,
			       readl_relaxed(dev->yuv_base + off + 0x10),
			       readl_relaxed(dev->yuv_base + off + 0x14),
			       readl_relaxed(dev->yuv_base + off + 0x34));
	}
	n += scnprintf(out + n, len - n,
		       "p5 4900=%08x/%x 4910=%08x 4bc0=%08x/%x 4bd0=%08x",
		       readl_relaxed(dev->yuv_base + 0x4900),
		       readl_relaxed(dev->yuv_base + 0x4904) & 0xf,
		       readl_relaxed(dev->yuv_base + 0x4910),
		       readl_relaxed(dev->yuv_base + 0x4bc0),
		       readl_relaxed(dev->yuv_base + 0x4bc4) & 0xf,
		       readl_relaxed(dev->yuv_base + 0x4bd0));
}

/* Every RAW-block output DMA that can be pointed at DRAM. Same
 * base/msb xsize/ysize readback as the YUV probe, so each programmed range can
 * be checked against the IOVAs RUBENS-MAPDMABUF reported. If the CAM_YUV ORIDMA
 * bounds are correct (they are), the write that corrupts the display must come
 * from one of these.
 */
static const u32 rubens_raw_dma_out[] = {
	0x4880,	/* IMGO_R1 */
	0x4930,	/* FHO_R1 */
	0x49e0,	/* AAHO_R1 */
	0x4a40,	/* AAO_R1 */
	0x4a90,	/* PDO_R1 */
	0x4bc0,	/* TNCSYO_R1 */
	0x4bf0,	/* AFO_R1 */
	0x4ca0,	/* TSFSO_R1 */
	0x4ce0,	/* LTMSO_R1 */
	0x4d20,	/* FLKO_R1 */
	0x4d60,	/* UFEO_R1 */
	0x4de0,	/* TSFSO_R2 */
};

static void rubens_raw_dma_probe(struct mtk_raw_device *dev, char *out, size_t len)
{
	int i, n = 0;

	for (i = 0; i < ARRAY_SIZE(rubens_raw_dma_out) && n < (int)len; i++) {
		u32 off = rubens_raw_dma_out[i];

		n += scnprintf(out + n, len - n, "%04x:%08x/%x %x/%x | ",
			       off,
			       readl_relaxed(dev->base + off),
			       readl_relaxed(dev->base + off + 4) & 0xf,
			       readl_relaxed(dev->base + off + 0x10),
			       readl_relaxed(dev->base + off + 0x14));
	}
}

/*
 * Round 19: whole-page readback (p_page_dump).  One read of the CAMCTL page a
 * few frames into the stream answers, in a single run, three questions that
 * per-register guesses could not:
 *   - which of the registers we programmed still hold our value,
 *   - which read back 0 / something else (configuration the hardware dropped),
 *   - which hold nonzero values we never wrote (a second writer: CQ SUB/SCQ/DB
 *     or a bootloader leftover).
 * The outer page is the live register file; base_inner is the CQ shadow page,
 * so dumping both also shows whether the CQ head actually reached the live
 * registers or stopped at the shadow.  Registers are read into a bounce buffer
 * because print_hex_dump needs linear memory, and the dump runs once per boot
 * so that read-clear status words are not consumed over and over.
 */
/*
 * Round 22 rework: the old dump called print_hex_dump() with 16 bytes per
 * row, i.e. 1280 rows x 2 pages = 2560 console lines printed from inside the
 * raw irq thread.  On this serial console that is ~23 s, the msg_fifo backed
 * up, dispatch only resumed at streamoff, and the stale SOF then walked into
 * the teardown race and oops'd in mtk_cam_qos_bw_calc (round 21).  The dump
 * now snapshots both pages into one bounce buffer (fast) and a workqueue
 * prints only non-zero rows, 8 words per row.
 */
static u32 *rubens_dump_buf;
static unsigned int rubens_dump_words;
static char rubens_dump_tag[16];
static struct work_struct rubens_dump_work;

static void rubens_print_nonzero(const u32 *page, unsigned int words,
				 const char *prefix)
{
	char line[112];
	unsigned int row, c;
	int len;
	bool gap = false;

	for (row = 0; row < words; row += 8) {
		bool nonzero = false;

		for (c = 0; c < 8 && row + c < words; c++)
			if (page[row + c]) {
				nonzero = true;
				break;
			}
		if (!nonzero) {
			gap = true;
			continue;
		}
		if (gap) {
			pr_info("%s    ...zero rows...\n", prefix);
			gap = false;
		}
		len = scnprintf(line, sizeof(line), "%05x:", row * 4);
		for (c = 0; c < 8 && row + c < words; c++)
			len += scnprintf(line + len, sizeof(line) - len,
					 " %08x", page[row + c]);
		pr_info("%s%s\n", prefix, line);
	}
}

static void rubens_dump_work_fn(struct work_struct *w)
{
	unsigned int words = rubens_dump_words;

	if (!rubens_dump_buf || !words)
		return;
	pr_info("RUBENS-DUMP(%s) outer\n", rubens_dump_tag);
	rubens_print_nonzero(rubens_dump_buf, words, "RUBENS-PAGE  ");
	pr_info("RUBENS-DUMP(%s) inner\n", rubens_dump_tag);
	rubens_print_nonzero(rubens_dump_buf + words, words, "RUBENS-PAGEI ");
	pr_info("RUBENS-DUMP(%s) end\n", rubens_dump_tag);
}

static struct mtk_raw_device *rubens_dbg_dev;
static unsigned int rubens_dbg_cnt;
static bool rubens_dbg_work_inited;
static struct work_struct rubens_dbg_work;

/* HALT/ULTRA/PREULTRA live in the CAMSYS page (cam->base, 0x1a000000), NOT
 * in the CAM page (raw_dev->base, 0x1a030000); earlier readouts sampled the
 * wrong page. */
static unsigned int rubens_halt_regs[] = {
	0x03c0, 0x03c4, 0x03c8, 0x03cc, 0x03d0,
	0x03d4, 0x03d8, 0x03dc, 0x03e0, 0x03e4,
};
static unsigned int rubens_prehalt_regs[] = {
	0x03f0, 0x03f4, 0x03f8, 0x03fc,
	0x0400, 0x0404, 0x0408, 0x040c,
};

/* Round 35: intra-frame P1 request/ready tracer.
 *
 * The CQSTAT/REQRDY prints sample the P1 handshake once, immediately after the
 * FRAME_START dispatch.  A single sample cannot tell "this module never
 * requested" from "it requested and was granted long before we looked", and
 * page31a only ever caught MOD0/MOD2 with pending requests mid-teardown.
 * p_reqtrace = N schedules a delayed work on the Nth FRAME_START that samples
 * the whole vector (RAW MOD/MOD2/MOD3/MOD5/MOD6, YUV MOD4/MOD5, FSEQ, INT_STAT)
 * 40 times, 5 ms apart, i.e. over ~200 ms = several frames at 30 fps.
 * Read-only.  0 = off (default).
 */
static int p_reqtrace;
module_param(p_reqtrace, int, 0644);
MODULE_PARM_DESC(p_reqtrace,
	"N>0: trace the P1 REQ/RDY vector 40x every 5 ms starting at the Nth FRAME_START");
static struct delayed_work rubens_rt_work;
static struct mtk_raw_device *rubens_rt_dev;
static bool rubens_rt_inited;
static unsigned int rubens_rt_seen;

static void rubens_reqtrace_work_fn(struct work_struct *work)
{
	struct mtk_raw_device *dev = rubens_rt_dev;
	int i;

	if (!dev)
		return;
	for (i = 0; i < 40; i++) {
		dev_info(dev->dev,
			 "RUBENS-RT i=%02d m0=%08x/%08x m2=%08x/%08x m3=%08x/%08x m5=%08x/%08x m6=%08x/%08x y4=%08x/%08x y5=%08x/%08x fseq=%08x int=%08x inter=%08x\n",
			 i,
			 readl_relaxed(dev->base + REG_CTL_RAW_MOD_REQ_STAT),
			 readl_relaxed(dev->base + REG_CTL_RAW_MOD_RDY_STAT),
			 readl_relaxed(dev->base + REG_CTL_RAW_MOD2_REQ_STAT),
			 readl_relaxed(dev->base + REG_CTL_RAW_MOD2_RDY_STAT),
			 readl_relaxed(dev->base + REG_CTL_RAW_MOD3_REQ_STAT),
			 readl_relaxed(dev->base + REG_CTL_RAW_MOD3_RDY_STAT),
			 readl_relaxed(dev->base + REG_CTL_RAW_MOD5_REQ_STAT),
			 readl_relaxed(dev->base + REG_CTL_RAW_MOD5_RDY_STAT),
			 readl_relaxed(dev->base + REG_CTL_RAW_MOD6_REQ_STAT),
			 readl_relaxed(dev->base + REG_CTL_RAW_MOD6_RDY_STAT),
			 readl_relaxed(dev->yuv_base + REG_CTL_RAW_MOD4_REQ_STAT),
			 readl_relaxed(dev->yuv_base + REG_CTL_RAW_MOD4_RDY_STAT),
			 readl_relaxed(dev->yuv_base + REG_CTL_RAW_MOD5_REQ_STAT),
			 readl_relaxed(dev->yuv_base + REG_CTL_RAW_MOD5_RDY_STAT),
			 readl_relaxed(dev->base + REG_FRAME_SEQ_NUM),
			 readl_relaxed(dev->base + REG_CTL_RAW_INT_STAT),
			 readl_relaxed(dev->base + REG_TG_INTER_ST));
		msleep(5);
	}
	dev_info(dev->dev, "RUBENS-RT end\n");
}

static void rubens_vendson_work_fn(struct work_struct *w)
{
	struct mtk_raw_device *dev = rubens_vendson_dev;
	u32 st = 0;
	int waited = 0;

	if (!dev) {
		pr_info("RUBENS-VENDSON no device\n");
		return;
	}

	/* K50 Round 65b: vendor runs this only once initial_cq_done == 1.
	 * Mirror that gate on hardware state: wait (bounded) for the CQ done
	 * status before touching VF, and report what actually happened.
	 */
	while (p_vendson_wait > 0 && waited < p_vendson_wait) {
		st = readl_relaxed(dev->base + REG_CTL_RAW_INT6_STAT);
		if (st & CAMCTL_CQ_THR0_DONE_ST)
			break;
		usleep_range(1000, 2000);
		waited++;
	}
	pr_info("RUBENS-VENDSON cq_done=%d waited_ms=%d int6=0x%08x\n",
		!!(st & CAMCTL_CQ_THR0_DONE_ST), waited, st);

	pr_info("RUBENS-VENDSON enter: before cq_en=0x%08x thr0=0x%08x vf=0x%08x path_cfg=0x%08x misc=0x%08x int_en=0x%08x vf_en=%d\n",
		readl_relaxed(dev->base + REG_CQ_EN),
		readl_relaxed(dev->base + REG_CQ_THR0_CTL),
		readl_relaxed(dev->base + REG_TG_VF_CON),
		readl_relaxed(dev->base + REG_TG_PATH_CFG),
		readl_relaxed(dev->base + REG_CTL_MISC),
		readl_relaxed(dev->base + REG_CTL_RAW_INT_EN),
		atomic_read(&dev->vf_en));

	/* the vendor sequence, verbatim */
	stream_on(dev, 1);

	pr_info("RUBENS-VENDSON done: cq_en=0x%08x thr0=0x%08x vf=0x%08x path_cfg=0x%08x scq=%lld vf_en=%d\n",
		readl_relaxed(dev->base + REG_CQ_EN),
		readl_relaxed(dev->base + REG_CQ_THR0_CTL),
		readl_relaxed(dev->base + REG_TG_VF_CON),
		readl_relaxed(dev->base + REG_TG_PATH_CFG),
		readl_relaxed(dev->base + REG_SCQ_START_PERIOD),
		atomic_read(&dev->vf_en));
}

static void rubens_dbgport_work_fn(struct work_struct *w)
{
	struct mtk_raw_device *raw_dev = rubens_dbg_dev;
	void __iomem *set, *port;
	u32 raw_vals[15], yuv_vals[15], sel_base;
	u32 halt[10], pre[8];
	int i;

	if (!raw_dev || !raw_dev->base)
		return;

	for (i = 0; i < 10; i++)
		halt[i] = readl_relaxed(raw_dev->cam->base + rubens_halt_regs[i]);
	for (i = 0; i < 8; i++)
		pre[i] = readl_relaxed(raw_dev->cam->base + rubens_prehalt_regs[i]);
	pr_info("RUBENS-HALT n=%u ultra=%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x pre=%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x\n",
		rubens_dbg_cnt,
		halt[0], halt[1], halt[2], halt[3], halt[4],
		halt[5], halt[6], halt[7], halt[8], halt[9],
		pre[0], pre[1], pre[2], pre[3],
		pre[4], pre[5], pre[6], pre[7]);

	/* Round 49: read the same control registers from BOTH banks.  CAMSYS
	 * double-buffers CAMCTL: the CQ writes one bank and the frame start
	 * swaps it in.  If 'o' and 'i' disagree here, the running config is not
	 * what the CQ loaded and every REQ/RDY reading is about the wrong bank.
	 */
	pr_info("RUBENS-BANKS o ctl=%08x en2=%08x m5=%08x m6=%08x misc=%08x senm=%08x vf=%08x path=%08x fseq=%08x\n",
		readl_relaxed(raw_dev->base + REG_CTL_EN),
		readl_relaxed(raw_dev->base + REG_CTL_EN2),
		readl_relaxed(raw_dev->base + REG_CTL_MOD5_EN),
		readl_relaxed(raw_dev->base + REG_CTL_MOD6_EN),
		readl_relaxed(raw_dev->base + REG_CTL_MISC),
		readl_relaxed(raw_dev->base + REG_TG_SEN_MODE),
		readl_relaxed(raw_dev->base + REG_TG_VF_CON),
		readl_relaxed(raw_dev->base + REG_TG_PATH_CFG),
		readl_relaxed(raw_dev->base + REG_FRAME_SEQ_NUM));
	if (raw_dev->base_inner)
		pr_info("RUBENS-BANKS i ctl=%08x en2=%08x m5=%08x m6=%08x misc=%08x senm=%08x vf=%08x path=%08x fseq=%08x\n",
			readl_relaxed(raw_dev->base_inner + REG_CTL_EN),
			readl_relaxed(raw_dev->base_inner + REG_CTL_EN2),
			readl_relaxed(raw_dev->base_inner + REG_CTL_MOD5_EN),
			readl_relaxed(raw_dev->base_inner + REG_CTL_MOD6_EN),
			readl_relaxed(raw_dev->base_inner + REG_CTL_MISC),
			readl_relaxed(raw_dev->base_inner + REG_TG_SEN_MODE),
			readl_relaxed(raw_dev->base_inner + REG_TG_VF_CON),
			readl_relaxed(raw_dev->base_inner + REG_TG_PATH_CFG),
			readl_relaxed(raw_dev->base_inner + REG_FRAME_SEQ_NUM));

	/* CQI/R2/R4 are the only MOD6 lanes that sit at REQ=1/RDY=0 (page34a).
	 * They are SMI read masters: if their base is unmapped, or auto-halt
	 * (HALT/ULTRA/PREULTRA) stopped their port, the fetch never completes
	 * and CQ execution starves.  Print what the CQ really programmed plus
	 * the error latches so the next boot can tell the two cases apart.
	 */
	pr_info("RUBENS-CQIRB o r1=%08x/%08x r2=%08x/%08x r3=%08x/%08x r4=%08x/%08x\n",
		readl_relaxed(raw_dev->base + REG_CQI_R1_BASE),
		readl_relaxed(raw_dev->base + REG_CQI_R1_BASE_MSB),
		readl_relaxed(raw_dev->base + REG_CQI_R2_BASE),
		readl_relaxed(raw_dev->base + REG_CQI_R2_BASE_MSB),
		readl_relaxed(raw_dev->base + REG_CQI_R3_BASE),
		readl_relaxed(raw_dev->base + REG_CQI_R3_BASE_MSB),
		readl_relaxed(raw_dev->base + REG_CQI_R4_BASE),
		readl_relaxed(raw_dev->base + REG_CQI_R4_BASE_MSB));
	if (raw_dev->base_inner)
		pr_info("RUBENS-CQIRB i r1=%08x/%08x r2=%08x/%08x r3=%08x/%08x r4=%08x/%08x\n",
			readl_relaxed(raw_dev->base_inner + REG_CQI_R1_BASE),
			readl_relaxed(raw_dev->base_inner + REG_CQI_R1_BASE_MSB),
			readl_relaxed(raw_dev->base_inner + REG_CQI_R2_BASE),
			readl_relaxed(raw_dev->base_inner + REG_CQI_R2_BASE_MSB),
			readl_relaxed(raw_dev->base_inner + REG_CQI_R3_BASE),
			readl_relaxed(raw_dev->base_inner + REG_CQI_R3_BASE_MSB),
			readl_relaxed(raw_dev->base_inner + REG_CQI_R4_BASE),
			readl_relaxed(raw_dev->base_inner + REG_CQI_R4_BASE_MSB));
	/* Deliberately NOT reading REG_CTL_RAW_INT_STAT/INT2_STAT here: those
	 * feed the IRQ decision, and this snapshots from a workqueue.  The main
	 * status (including the error bits) is already printed by the IRQ side
	 * as RUBENS-RAWEN.
	 */
	pr_info("RUBENS-ERRSTAT int6=%08x int7=%08x rcnt=%08x seq=%08x\n",
		readl_relaxed(raw_dev->base + REG_CTL_RAW_INT6_STAT),
		readl_relaxed(raw_dev->base + REG_CTL_RAW_INT7_STAT),
		readl_relaxed(raw_dev->base + REG_CAMCTL_FBC_RCNT_INC),
		readl_relaxed(raw_dev->base + REG_FRAME_SEQ_NUM));

	/* DEBUG_TOP_SEL 0xa = top rdyreq, DEBUG_MOD_SEL 1 = rdyreq_dbg_data.
	 * Vendor also programs SNAPSHOT_SEL (event << 16) and DBG_SET2 = event;
	 * without them the port mux stays off and every read returns 0.  We
	 * snapshot on ALL_THE_TIME (bit0) rather than TG_OVERRUN (bit1) so the
	 * port also reports live rdyreq data while no overrun ever fires.
	 */
	sel_base = (0xa << 12) | 0x1;
	set = raw_dev->base + REG_CTL_DBG_SET;
	writel_relaxed(((u32)1 << 16) | (0xa << 12), set);
	writel_relaxed(1, raw_dev->base + REG_CTL_DBG_SET2);
	wmb();
	port = raw_dev->base + REG_CTL_DBG_PORT;
	for (i = 0; i < 15; i++) {
		u32 sel = (i < 7) ? i : ((i < 14) ? (i + 1) : 0xf);

		writel_relaxed(sel_base | (sel << 8), set);
		raw_vals[i] = readl_relaxed(port);
	}
	for (i = 0; i < 15; i++)
		yuv_vals[i] = 0;
	if (raw_dev->yuv_base) {
		set = raw_dev->yuv_base + REG_CTL_DBG_SET;
		port = raw_dev->yuv_base + REG_CTL_DBG_PORT;
		writel_relaxed(((u32)1 << 16) | (0xa << 12), set);
		writel_relaxed(1, raw_dev->yuv_base + REG_CTL_DBG_SET2);
		wmb();
		for (i = 0; i < 15; i++) {
			u32 sel = (i < 7) ? i : ((i < 14) ? (i + 1) : 0xf);

			writel_relaxed(sel_base | (sel << 8), set);
			yuv_vals[i] = readl_relaxed(port);
		}
	}

	pr_info("RUBENS-RDYREQ n=%u rawen=%08x intstat=%08x int6=%08x fseq=%08x\n",
		rubens_dbg_cnt,
		readl_relaxed(raw_dev->base + REG_CTL_RAW_INT_EN),
		readl_relaxed(raw_dev->base + REG_CTL_RAW_INT_STAT),
		readl_relaxed(raw_dev->base + REG_CTL_RAW_INT6_STAT),
		readl_relaxed(raw_dev->base + REG_FRAME_SEQ_NUM));
	pr_info("RUBENS-RDYREQ raw req=%08x %08x %08x %08x %08x %08x %08x\n",
		raw_vals[0], raw_vals[1], raw_vals[2], raw_vals[3],
		raw_vals[4], raw_vals[5], raw_vals[6]);
	pr_info("RUBENS-RDYREQ raw rdy=%08x %08x %08x %08x %08x %08x %08x latch=%08x\n",
		raw_vals[7], raw_vals[8], raw_vals[9], raw_vals[10],
		raw_vals[11], raw_vals[12], raw_vals[13], raw_vals[14]);
	pr_info("RUBENS-RDYREQ yuv req=%08x %08x %08x %08x %08x %08x %08x\n",
		yuv_vals[0], yuv_vals[1], yuv_vals[2], yuv_vals[3],
		yuv_vals[4], yuv_vals[5], yuv_vals[6]);
	pr_info("RUBENS-RDYREQ yuv rdy=%08x %08x %08x %08x %08x %08x %08x latch=%08x\n",
		yuv_vals[7], yuv_vals[8], yuv_vals[9], yuv_vals[10],
		yuv_vals[11], yuv_vals[12], yuv_vals[13], yuv_vals[14]);
	if (raw_dev->yuv_base)
		pr_info("RUBENS-YMOD req=%08x/%08x/%08x/%08x/%08x rdy=%08x/%08x/%08x/%08x/%08x en5=%08x en6=%08x misc=%08x\n",
			readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD_REQ_STAT),
			readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD2_REQ_STAT),
			readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD3_REQ_STAT),
			readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD4_REQ_STAT),
			readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD5_REQ_STAT),
			readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD_RDY_STAT),
			readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD2_RDY_STAT),
			readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD3_RDY_STAT),
			readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD4_RDY_STAT),
			readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD5_RDY_STAT),
			readl_relaxed(raw_dev->yuv_base + REG_CTL_MOD5_EN),
			readl_relaxed(raw_dev->yuv_base + REG_CTL_MOD6_EN),
			readl_relaxed(raw_dev->yuv_base + REG_CTL_MISC));
}

/* Called from the irq thread: snapshot both pages and defer printing. */
static void rubens_snap_pages(struct mtk_raw_device *raw_dev, const char *tag)
{
	unsigned int bytes = 0x5000;	/* DT resources are 0x8000: safe */
	unsigned int words = bytes / 4, i;
	static bool work_inited;

	if (!work_inited) {
		INIT_WORK(&rubens_dump_work, rubens_dump_work_fn);
		work_inited = true;
	}
	if (!raw_dev->base || !raw_dev->base_inner)
		return;
	if (words != rubens_dump_words || !rubens_dump_buf) {
		u32 *nb = kcalloc(words * 2, sizeof(u32), GFP_ATOMIC);

		kfree(rubens_dump_buf);
		if (!nb) {
			rubens_dump_buf = NULL;
			rubens_dump_words = 0;
			return;
		}
		rubens_dump_buf = nb;
		rubens_dump_words = words;
	}
	for (i = 0; i < words; i++)
		rubens_dump_buf[i] = readl_relaxed(raw_dev->base + i * 4);
	for (i = 0; i < words; i++)
		rubens_dump_buf[words + i] =
			readl_relaxed(raw_dev->base_inner + i * 4);
	strscpy(rubens_dump_tag, tag, sizeof(rubens_dump_tag));
	schedule_work(&rubens_dump_work);
}

static void rubens_tbl_chk(struct mtk_raw_device *raw_dev)
{
	static const unsigned int tbl[][2] = {
		{ 0x6000, 511 },
		{ 0x67fc, 511 },
		{ 0x6ff8, 511 },
		{ 0x77f4, 303 },
	};
	unsigned int t;

	if (!raw_dev->base)
		return;
	for (t = 0; t < ARRAY_SIZE(tbl); t++) {
		unsigned int off = tbl[t][0], n = tbl[t][1], i, nz = 0;
		u32 sum = 0, fnv = 0x811c9dc5, w0 = 0, wl = 0;

		for (i = 0; i < n; i++) {
			u32 v = readl_relaxed(raw_dev->base + off + i * 4);

			sum += v;
			fnv ^= v;
			fnv *= 0x01000193;
			if (v)
				nz++;
			if (i == 0)
				w0 = v;
			if (i == n - 1)
				wl = v;
		}
		dev_info(raw_dev->dev,
			 "RUBENS-TBLCHK off=%#06x n=%u nz=%u sum=%08x fnv=%08x w0=%08x wl=%08x\n",
			 off, n, nz, sum, fnv, w0, wl);
	}
}

static void rubens_page_dump(struct mtk_raw_device *raw_dev,
			     const struct mtk_camsys_irq_info *irq_info)
{
	dev_info(raw_dev->dev,
		 "RUBENS-PAGEINT irq_type=%d frm=%d/%d head_n=%d "
		 "head=%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x "
		 "tg_sen_wr=%08x tg_vf_wr=%08x p_tg_sen=%d p_misc=%d p_dcm=%d "
		 "p_feature=%d p_swpass1=%d\n",
		 irq_info->irq_type, irq_info->frame_idx_inner,
		 irq_info->frame_idx, rubens_head_intent_n,
		 rubens_head_intent[0], rubens_head_intent[1],
		 rubens_head_intent[2], rubens_head_intent[3],
		 rubens_head_intent[4], rubens_head_intent[5],
		 rubens_head_intent[6], rubens_head_intent[7],
		 rubens_head_intent[8], rubens_head_intent[9],
		 rubens_head_intent[10],
		 rubens_tg_sen_wr, rubens_tg_vf_wr,
		 p_tg_sen, p_misc, p_dcm, p_feature, p_swpass1);

	{
		char probe[256];

		rubens_imgo_probe(raw_dev, probe, sizeof(probe));
		dev_info(raw_dev->dev, "RUBENS-PAGEPROBE imgo %s\n", probe);
		rubens_yuv_probe_data(raw_dev, probe, sizeof(probe));
		dev_info(raw_dev->dev, "RUBENS-PAGEPROBE yuv %s\n", probe);
	}

	/* Round 21: the CTL page (0x000-0x7ff) was the only range read back in
	 * round 19c.  The P1 pipeline modules (0x1000-0x2fff) and the output
	 * DMA blocks (IMGO 0x4880 / FHO 0x4930 / AAO 0x4a40 / PDO 0x4a90 /
	 * AFO 0x4bf0) were never compared against the hardware, so "no IMGO
	 * command issued" could still mean "the block is not programmed where
	 * the engine reads it".  Both resources are 0x8000 in the DT, so the
	 * whole 0x5000 register window is safe to read.
	 */
	if (p_tbl_chk)
		rubens_tbl_chk(raw_dev);
	rubens_snap_pages(raw_dev, "pre");
}

/* K50 Round 50: p_selfheal —— 停摆自愈。
 * 取证结论（docs/STALL_FIX_20261126.md §12）：坏 boot 与好 boot 的可读寄存器现场逐字段
 * 相同，差异在不可读的引擎/环状态，而"重开流"能清除它。这里在检测到连续 N 个
 * FRAME_START 没有 FRAME_DONE 时，于 work 上下文里直接复刻 stream_off/stream_on
 * （不经过 vb2 的 stop_streaming，因此不会把用户态缓冲区以 ERROR 归还）。
 */
atomic_t rubens_c_selfheal = ATOMIC_INIT(0);

static void rubens_selfheal_work_fn(struct work_struct *work)
{
	struct mtk_raw_device *raw_dev = rubens_she_rdev;
	struct mtk_cam_device *cam;
	struct mtk_cam_ctx *ctx = NULL;
	int i;

	if (!raw_dev || !raw_dev->cam)
		return;
	cam = raw_dev->cam;
	for (i = 0; i < cam->max_stream_num; i++) {
		struct mtk_cam_ctx *c = &cam->ctxs[i];

		if (!c->streaming || !c->pipe)
			continue;
		if (!(c->used_raw_dev & (1u << raw_dev->id)) &&
		    c->used_raw_dev != raw_dev->id)
			continue;
		ctx = c;
		break;
	}
	if (!ctx) {
		dev_info(raw_dev->dev, "K50-SELFHEAL no ctx (raw %u) n=%u\n",
			 raw_dev->id, cam->max_stream_num);
		return;
	}
	atomic_inc(&rubens_c_selfheal);
	dev_info(raw_dev->dev, "K50-SELFHEAL off ctx=%d n=%d\n",
		 ctx->stream_id, atomic_read(&rubens_c_selfheal));
	mtk_cam_ctx_stream_off(ctx);
	msleep(30);
	dev_info(raw_dev->dev, "K50-SELFHEAL on ctx=%d\n", ctx->stream_id);
	mtk_cam_ctx_stream_on(ctx);
}

/* K50: called from the SOF/apply path (mtk_cam-ctrl.c) when the FBC poll
 * detects a DMA stall that p_fbcto_skip cannot ride out - schedule the
 * same stream_off/on selfheal the M1 (no-SOF) path uses. */
void rubens_selfheal_schedule(struct mtk_raw_device *d)
{
	if (!d)
		return;
	rubens_she_rdev = d;
	if (!rubens_she_inited) {
		INIT_DELAYED_WORK(&rubens_selfheal_dwork,
				  rubens_selfheal_work_fn);
		rubens_she_inited = true;
	}
	schedule_delayed_work(&rubens_selfheal_dwork, msecs_to_jiffies(20));
}

/* K50 (12-12): time the thread-IRQ loop so the 5/s consumption rate can be
 * attributed to a phase instead of guessed.  Prints every 30 messages. */
static int p_thr_tm = 0;
module_param(p_thr_tm, int, 0644);
MODULE_PARM_DESC(p_thr_tm, "K50: time the thread-IRQ loop (loop body vs isr_event)");

static irqreturn_t mtk_thread_irq_raw(int irq, void *data)
{
	struct mtk_raw_device *raw_dev = (struct mtk_raw_device *)data;
	struct mtk_camsys_irq_info irq_info;
	static int page_dump_seen;
	static bool page_dump_done;
	static int page_dump_post_seen;

	if (unlikely(atomic_cmpxchg(&raw_dev->is_fifo_overflow, 1, 0)))
		dev_info(raw_dev->dev, "msg fifo overflow\n");

	while (kfifo_len(&raw_dev->msg_fifo) >= sizeof(irq_info)) {
		ktime_t _t0 = p_thr_tm ? ktime_get() : 0;
		int len = kfifo_out(&raw_dev->msg_fifo, &irq_info, sizeof(irq_info));

		WARN_ON(len != sizeof(irq_info));

		dev_dbg(raw_dev->dev, "ts=%lu irq_type %d, req:%d/%d\n",
			irq_info.ts_ns / 1000,
			irq_info.irq_type,
			irq_info.frame_idx_inner,
			irq_info.frame_idx);
		/* Round 19 page readback: fire once, at the Nth irq message. */
		if (p_page_dump > 0 && !page_dump_done &&
		    ++page_dump_seen >= p_page_dump) {
			page_dump_done = true;
			rubens_page_dump(raw_dev, &irq_info);
		}
		/* Round 28: 坏 boot 自动取证。
		 * 判据（docs/ONDEVICE_STALL_20261125.md §9）：坏 boot 里一次
		 * FRAME_DONE 都没有，只有 FRAME_START 与 AFO_DONE 交替。
		 * 这里在"还没有任何 FRAME_DONE、但 SOF 已经来了 N 个"时抓一次现场，
		 * 好 boot 永远不会触发。 */
		{
			static bool stall_fd_seen;
			static bool stall_dumped;
			static int stall_fs;

			/* 判据修正（2026-11-25 22:3x）：坏态可以发生在**任意一帧**，
			 * 不只在首帧（s4：第 1 帧正常、之后 130+ 个 SOF 全程不闭合）。
			 * 所以要按"连续多少个 FRAME_START 没有 FRAME_DONE"计数，
			 * 而不是"整 boot 有没有过 FRAME_DONE"。 */
			if (irq_info.irq_type & (1 << CAMSYS_IRQ_FRAME_DONE)) {
				stall_fd_seen = true;
				stall_fs = 0;
			}
			{
				static int snap_fs;

				if (p_snap_sof > 0 &&
				    (irq_info.irq_type & (1 << CAMSYS_IRQ_FRAME_START)) &&
				    ++snap_fs == p_snap_sof)
					stall_fs = p_stall_sof - 1;
			}
			/* K50 Round 86: 只重启 CQ 引擎的软自愈（不动 vb2 队列）。
			 * 放在 stall_dumped 门之外，每 p_stall_sof 个无完成的 FRAME_START 触发一次。 */
			if (p_cq_restart > 0 &&
			    (irq_info.irq_type & (1 << CAMSYS_IRQ_FRAME_START)) &&
			    stall_fs > 0 && !(stall_fs % p_stall_sof)) {
				u32 ctl = readl_relaxed(raw_dev->base + REG_CQ_THR0_CTL);
				u32 badr = readl_relaxed(raw_dev->base + REG_CQ_THR0_BASEADDR);
				u32 bmsb = readl_relaxed(raw_dev->base + REG_CQ_THR0_BASEADDR_MSB);
				u32 dsz = readl_relaxed(raw_dev->base + REG_CQ_THR0_DESC_SIZE);

				writel_relaxed(0, raw_dev->base + REG_CQ_THR0_CTL);
				wmb();
				udelay(5);
				writel_relaxed(badr, raw_dev->base + REG_CQ_THR0_BASEADDR);
				writel_relaxed(bmsb, raw_dev->base + REG_CQ_THR0_BASEADDR_MSB);
				writel_relaxed(dsz, raw_dev->base + REG_CQ_THR0_DESC_SIZE);
				writel_relaxed(ctl | BIT(0), raw_dev->base + REG_CQ_THR0_CTL);
				atomic_inc(&rubens_c_cq_restart);
				pr_info("RUBENS-CQRESTART n=%d sof=%d ctl=%08x base=%08x size=%08x\n",
					atomic_read(&rubens_c_cq_restart), stall_fs,
					ctl, badr, dsz);
			}
			if (p_stall_dump > 0 && !stall_dumped &&
			    (irq_info.irq_type & (1 << CAMSYS_IRQ_FRAME_START)) &&
			    ++stall_fs >= p_stall_sof) {
				stall_dumped = true;
				if (p_selfheal > 0) {
					rubens_she_rdev = raw_dev;
					if (!rubens_she_inited) {
						INIT_DELAYED_WORK(&rubens_selfheal_dwork,
								  rubens_selfheal_work_fn);
						rubens_she_inited = true;
					}
					schedule_delayed_work(&rubens_selfheal_dwork,
							      msecs_to_jiffies(20));
				}
				dev_info(raw_dev->dev,
					 "RUBENS-STALL sof=%d no FRAME_DONE yet (<- bad boot). CQ_EN=%08x/%08x SUBEN=%08x SUBCTL=%08x THR0CTL=%08x TRIG=%08x PERIOD=%08x PASS1=%08x INT6en=%08x INT6st=%08x INT7en=%08x INT7st=%08x VF=%08x MOD5en=%x MOD5rq=%08x MOD5rd=%08x MOD6en=%x MOD6rq=%08x MOD6rd=%08x\n",
					 stall_fs,
					 readl_relaxed(raw_dev->base + REG_CQ_EN),
					 readl_relaxed(raw_dev->base_inner + REG_CQ_EN),
					 readl_relaxed(raw_dev->base + REG_CQ_SUB_CQ_EN),
					 readl_relaxed(raw_dev->base + REG_CQ_SUB_THR0_CTL),
					 readl_relaxed(raw_dev->base + REG_CQ_THR0_CTL),
					 readl_relaxed(raw_dev->base + REG_SCQ_CQ_TRIG_TIME),
					 readl_relaxed(raw_dev->base + REG_SCQ_START_PERIOD),
					 readl_relaxed(raw_dev->base + REG_CTL_SW_PASS1_DONE),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_INT6_EN),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_INT6_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_INT7_EN),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_INT7_STAT),
					 readl_relaxed(raw_dev->base + REG_TG_VF_CON),
					 readl_relaxed(raw_dev->base + REG_CTL_MOD5_EN),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD5_REQ_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD5_RDY_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_MOD6_EN),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD6_REQ_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD6_RDY_STAT));
				dev_info(raw_dev->dev,
					 "RUBENS-STALL2 EN=%08x EN2=%08x START=%08x MODen=%08x MOD2en=%08x MOD3en=%08x Mreq=%08x/%08x/%08x/%08x/%08x/%08x Mrdy=%08x/%08x/%08x/%08x/%08x/%08x I1st=%08x I2st=%08x I3st=%08x I4st=%08x I5st=%08x SEQ=%08x SOFcnt=%08x\n",
					 readl_relaxed(raw_dev->base_inner + REG_CTL_EN),
					 readl_relaxed(raw_dev->base_inner + REG_CTL_EN2),
					 readl_relaxed(raw_dev->base_inner + REG_CTL_START),
					 readl_relaxed(raw_dev->base_inner + REG_CTL_MOD5_EN),
					 readl_relaxed(raw_dev->base_inner + REG_CTL_MOD6_EN),
					 readl_relaxed(raw_dev->base_inner + 0x0018),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD_REQ_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD2_REQ_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD3_REQ_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD4_REQ_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD5_REQ_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD6_REQ_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD_RDY_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD2_RDY_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD3_RDY_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD4_RDY_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD5_RDY_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD6_RDY_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_INT_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_INT2_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_INT3_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_INT4_STAT),
					 readl_relaxed(raw_dev->base + REG_CTL_RAW_INT5_STAT),
					 readl_relaxed(raw_dev->base + REG_FRAME_SEQ_NUM),
					 readl_relaxed(raw_dev->base + REG_TG_FRMSIZE_ST) & 0xffff);
				rubens_page_dump(raw_dev, &irq_info);
			}
		}
		if (p_regdump)
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-REG t=%d seq=%d/%d CQ_EN=%08x/%08x SUBEN=%08x SUBCTL=%08x THR0CTL=%08x TRIG=%08x PERIOD=%08x PASS1=%08x INT6=%08x INT7=%08x VF=%08x MOD5=%x MOD6=%x\n",
				irq_info.irq_type, irq_info.frame_idx_inner,
				irq_info.frame_idx,
				readl_relaxed(raw_dev->base + REG_CQ_EN),
				readl_relaxed(raw_dev->base_inner + REG_CQ_EN),
				readl_relaxed(raw_dev->base + REG_CQ_SUB_CQ_EN),
				readl_relaxed(raw_dev->base + REG_CQ_SUB_THR0_CTL),
				readl_relaxed(raw_dev->base + REG_CQ_THR0_CTL),
				readl_relaxed(raw_dev->base + REG_SCQ_CQ_TRIG_TIME),
				readl_relaxed(raw_dev->base + REG_SCQ_START_PERIOD),
				readl_relaxed(raw_dev->base + REG_CTL_SW_PASS1_DONE),
				readl_relaxed(raw_dev->base + REG_CTL_RAW_INT6_STAT),
				readl_relaxed(raw_dev->base + REG_CTL_RAW_INT7_STAT),
				readl_relaxed(raw_dev->base + REG_TG_VF_CON),
				readl_relaxed(raw_dev->base + REG_CTL_MOD5_EN),
				readl_relaxed(raw_dev->base + REG_CTL_MOD6_EN));
		/* Round 27: per-frame CQ/frame handshake readout.
		 *
		 * The pending question is not "is the payload right" but "does the
		 * hardware see a *valid frame* CQ": the CQ base must be re-armed per
		 * frame (upstream does it from the SOF path against the dequeued
		 * frame seq) and REG_FRAME_SEQ_NUM only advances when a frame is
		 * closed on the hardware side.  Print both, plus the REQ/RDY
		 * pairing split into "wait-data" (REQ=1,RDY=0 -> stalled) and
		 * "wait-sched" (REQ=1,RDY=1 -> ready but never issued).
		 */
		if (p_regdump) {
			u32 cq_base = readl_relaxed(raw_dev->base + REG_CQ_THR0_BASEADDR);
			u32 cq_msb = readl_relaxed(raw_dev->base + REG_CQ_THR0_BASEADDR_MSB);
			u32 cq_size = readl_relaxed(raw_dev->base + REG_CQ_THR0_DESC_SIZE);
			u32 cq_ctl = readl_relaxed(raw_dev->base + REG_CQ_THR0_CTL);
			u32 sb_base = readl_relaxed(raw_dev->base + REG_CQ_SUB_THR0_BASEADDR_2);
			u32 sb_msb = readl_relaxed(raw_dev->base + REG_CQ_SUB_THR0_BASEADDR_MSB_2);
			u32 sb_size = readl_relaxed(raw_dev->base + REG_CQ_SUB_THR0_DESC_SIZE_2);
			u32 fseq = readl_relaxed(raw_dev->base + REG_FRAME_SEQ_NUM);
			u32 m5rq = readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD5_REQ_STAT);
			u32 m5rd = readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD5_RDY_STAT);
			u32 m6rq = readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD6_REQ_STAT);
			u32 m6rd = readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD6_RDY_STAT);

			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-CQSTAT base=%08x msb=%08x dsize=%u ctl=%08x sub=%08x/%08x/%u fseq=%08x int6=%08x m5rq=%08x m5rd=%08x m6rq=%08x m6rd=%08x waitdata5=%08x waitsched5=%08x\n",
				cq_base, cq_msb, cq_size, cq_ctl,
				sb_base, sb_msb, sb_size,
				fseq,
				readl_relaxed(raw_dev->base + REG_CTL_RAW_INT6_STAT),
				m5rq, m5rd, m6rq, m6rd,
				m5rq & ~m5rd, m5rq & m5rd);
			/* K50 Round 48: the four P1-side counters that vendor's
			 * camsys_cq_done_handle (lib3a.ccu @0x8740) reads right
			 * after a CQ done.  None of them exist in our regs.h, and
			 * they tell us whether P1 moved at all.
			 */
			if (p_cqdone_probe) {
				dev_info_ratelimited(raw_dev->dev,
					     "RUBENS-P1CNT r0010=%08x r0064=%08x r2508=%08x r2600=%08x r2acc=%08x mod5req=%08x\n",
					     readl_relaxed(raw_dev->base + 0x0010),
					     readl_relaxed(raw_dev->base + 0x0064),
					     readl_relaxed(raw_dev->base + 0x2508),
					     readl_relaxed(raw_dev->base + 0x2600),
					     readl_relaxed(raw_dev->base + 0x2acc),
					     readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD5_REQ_STAT));
			}
			/* Round 31a: full MOD0..MOD6 REQ/RDY pairing.  The
			 * question is whether ULC (MOD6 bit3) is the only
			 * stalled module or whether other CAMCTL modules
			 * also sit in REQ=1/RDY=0.
			 */
			{
				u32 r0 = readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD_REQ_STAT);
				u32 r2 = readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD2_REQ_STAT);
				u32 r3 = readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD3_REQ_STAT);
				u32 d0 = readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD_RDY_STAT);
				u32 d2 = readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD2_RDY_STAT);
				u32 d3 = readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD3_RDY_STAT);

				dev_info_ratelimited(raw_dev->dev,
					"RUBENS-REQRDY m0=%08x/%08x m2=%08x/%08x m3=%08x/%08x m5=%08x/%08x m6=%08x/%08x w0=%08x w2=%08x w3=%08x w5=%08x w6=%08x\n",
					r0, d0, r2, d2, r3, d3,
					m5rq, m5rd, m6rq, m6rd,
					r0 & ~d0, r2 & ~d2, r3 & ~d3,
					m5rq & ~m5rd, m6rq & ~m6rd);
			}
		}
		/* Undocumented CAMCTL words 0x018..0x028: only libccd ever
		 * programs them; print them so the p_head_ext replay can be
		 * verified against what the hardware actually latched.
		 */
		if (p_regdump && raw_dev->base)
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-HEADREG h018=%08x h01c=%08x h020=%08x h024=%08x h028=%08x\n",
				readl_relaxed(raw_dev->base + 0x0018),
				readl_relaxed(raw_dev->base + 0x001c),
				readl_relaxed(raw_dev->base + 0x0020),
				readl_relaxed(raw_dev->base + 0x0024),
				readl_relaxed(raw_dev->base + 0x0028));
		if (p_regdump)
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-MREQ mod=%08x mod2=%08x mod3=%08x mod4=%08x mod5=%08x mod6=%08x\n",
				readl_relaxed(raw_dev->base +
					      REG_CTL_RAW_MOD_REQ_STAT),
				readl_relaxed(raw_dev->base +
					      REG_CTL_RAW_MOD2_REQ_STAT),
				readl_relaxed(raw_dev->base +
					      REG_CTL_RAW_MOD3_REQ_STAT),
				readl_relaxed(raw_dev->yuv_base +
					      REG_CTL_RAW_MOD4_REQ_STAT),
				readl_relaxed(raw_dev->base +
					      REG_CTL_RAW_MOD5_REQ_STAT),
				readl_relaxed(raw_dev->base +
					      REG_CTL_RAW_MOD6_REQ_STAT));
		if (p_regdump)
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-MRDY mod=%08x mod2=%08x mod3=%08x mod4=%08x mod5=%08x mod6=%08x dcm5=%08x dcm6=%08x\n",
				readl_relaxed(raw_dev->base +
					      REG_CTL_RAW_MOD_RDY_STAT),
				readl_relaxed(raw_dev->base +
					      REG_CTL_RAW_MOD2_RDY_STAT),
				readl_relaxed(raw_dev->base +
					      REG_CTL_RAW_MOD3_RDY_STAT),
				readl_relaxed(raw_dev->yuv_base +
					      REG_CTL_RAW_MOD4_RDY_STAT),
				readl_relaxed(raw_dev->base +
					      REG_CTL_RAW_MOD5_RDY_STAT),
				readl_relaxed(raw_dev->base +
					      REG_CTL_RAW_MOD6_RDY_STAT),
				readl_relaxed(raw_dev->base +
					      REG_CTL_RAW_MOD5_DCM_DIS),
				readl_relaxed(raw_dev->base +
					      REG_CTL_RAW_MOD6_DCM_DIS));
		if (p_regdump)
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-YINT raw=%08x yuv=%08x yuvint2=%08x yuvint4=%08x YUVO=%08x/%x BO=%08x/%x CO=%08x/%x\n",
				readl_relaxed(raw_dev->base + REG_CTL_RAW_INT_STAT),
				readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_INT_STAT),
				readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_INT2_STAT),
				readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_INT4_STAT),
				readl_relaxed(raw_dev->yuv_base + 0x4200),
				readl_relaxed(raw_dev->yuv_base + 0x4204) & 0xf,
				readl_relaxed(raw_dev->yuv_base + 0x42b0),
				readl_relaxed(raw_dev->yuv_base + 0x42b4) & 0xf,
				readl_relaxed(raw_dev->yuv_base + 0x4360),
				readl_relaxed(raw_dev->yuv_base + 0x4364) & 0xf);

		if (p_regdump)
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-FEED raw[en=%08x e2=%08x e3=%08x c=%08x m5=%08x m6=%08x path=%08x int=%08x rq=%08x rd=%08x] "
				"yuv[en=%08x e2=%08x e3=%08x c=%08x m5=%08x m6=%08x int=%08x rq=%08x rd=%08x]\n",
				readl_relaxed(raw_dev->base + 0x000),
				readl_relaxed(raw_dev->base + 0x004),
				readl_relaxed(raw_dev->base + 0x008),
				readl_relaxed(raw_dev->base + 0x00c),
				readl_relaxed(raw_dev->base + 0x010),
				readl_relaxed(raw_dev->base + 0x014),
				readl_relaxed(raw_dev->base + REG_TG_PATH_CFG),
				readl_relaxed(raw_dev->base + 0x104),
				readl_relaxed(raw_dev->base + 0x350),
				readl_relaxed(raw_dev->base + 0x370),
				readl_relaxed(raw_dev->yuv_base + 0x000),
				readl_relaxed(raw_dev->yuv_base + 0x004),
				readl_relaxed(raw_dev->yuv_base + 0x008),
				readl_relaxed(raw_dev->yuv_base + 0x00c),
				readl_relaxed(raw_dev->yuv_base + 0x010),
				readl_relaxed(raw_dev->yuv_base + 0x014),
				readl_relaxed(raw_dev->yuv_base + 0x104),
				readl_relaxed(raw_dev->yuv_base + 0x350),
				readl_relaxed(raw_dev->yuv_base + 0x370));

		if (p_regdump) {
			u32 fsdec = readl_relaxed(raw_dev->base + REG_TG_FRMSIZE_ST);
			u32 fsr = readl_relaxed(raw_dev->base + REG_TG_FRMSIZE_ST_R);
			u32 isdec = readl_relaxed(raw_dev->base + REG_TG_INTER_ST);
			u32 sendec = readl_relaxed(raw_dev->base + 0x700);

			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-TG raw tg=%08x/%08x/%08x/%08x crop=%08x/%08x/%08x/%08x dcif=%08x SEN=%08x/%08x/%08x fs=%08x inter=%08x\n",
				readl_relaxed(raw_dev->base + 0x700),
				readl_relaxed(raw_dev->base + 0x704),
				readl_relaxed(raw_dev->base + 0x708),
				readl_relaxed(raw_dev->base + 0x70c),
				readl_relaxed(raw_dev->base + 0x718),
				readl_relaxed(raw_dev->base + 0x71c),
				readl_relaxed(raw_dev->base + 0x720),
				readl_relaxed(raw_dev->base + 0x724),
				readl_relaxed(raw_dev->base + 0x75c),
				readl_relaxed(raw_dev->base + 0x760),
				readl_relaxed(raw_dev->base + 0x764),
				readl_relaxed(raw_dev->base + 0x768),
				fsdec, isdec);
			/* Decode the two TG status registers the vendor only dumps.
			 * CAMSV_TG_INTER_ST (vendor mtk_cam-sv-regs.h:348) gives the
			 * frame counters: if CAM_FRM_CNT / CAM_TOTAL_FRM stay 0 the
			 * TG never finished a single frame, which is exactly what a
			 * pixel-width mismatch between cam_mux and TG looks like.
			 * fs (FRMSIZE_ST) high half is the per-line pixel count the
			 * TG accumulated: 0x3c0 = 960 = 1920/2 was the smoking gun
			 * for "mux sends 4ppc, TG counts 2ppc". */
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-TGDEC dbl=%u(ppc=%u) frm_cnt=%u frm_tot=%u out_rdy=%u out_req=%u vfdata=%u cam_cs=%u idle_st=%u line_px=%u fs_r=%08x\n",
				(sendec >> 4) & 0x3, 1u << ((sendec >> 4) & 0x3),
				(isdec >> 16) & 0xff, (isdec >> 24) & 0xff,
				(isdec >> 1) & 1, (isdec >> 2) & 1,
				isdec & 1, (isdec >> 8) & 0x3f,
				(isdec >> 8) & 1, fsdec & 0xffff, fsr);
		}
		/* Shadow ("inner") page: the CQ programs the outer page, the engine
		 * runs off the inner one.  If the inner copy never latched, every
		 * outer read looks perfect while the hardware sees zeros -> no TG,
		 * no interrupts, no DMA.  Read-only comparison. */
		if (p_regdump)
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-INNER ctl_en=%08x mod5=%08x mod6=%08x tg=%08x vf=%08x misc=%08x grab=%08x/%08x imgo=%08x/%08x sz=%08x/%08x/%08x crp=%08x/%08x\n",
				readl_relaxed(raw_dev->base_inner + REG_CTL_EN),
				readl_relaxed(raw_dev->base_inner + REG_CTL_MOD5_EN),
				readl_relaxed(raw_dev->base_inner + REG_CTL_MOD6_EN),
				readl_relaxed(raw_dev->base_inner + REG_TG_SEN_MODE),
				readl_relaxed(raw_dev->base_inner + REG_TG_VF_CON),
				readl_relaxed(raw_dev->base_inner + REG_CTL_MISC),
				readl_relaxed(raw_dev->base_inner + REG_TG_SEN_GRAB_PXL),
				readl_relaxed(raw_dev->base_inner + REG_TG_SEN_GRAB_LIN),
				readl_relaxed(raw_dev->base_inner + REG_IMGO_R1_BASE),
				readl_relaxed(raw_dev->base_inner + REG_IMGO_R1_BASE + 4),
				readl_relaxed(raw_dev->base_inner + 0x4890),
				readl_relaxed(raw_dev->base_inner + 0x4894),
				readl_relaxed(raw_dev->base_inner + 0x4898),
				readl_relaxed(raw_dev->base_inner + 0x0c00),
				readl_relaxed(raw_dev->base_inner + 0x0c04));
		if (p_regdump)
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-YUVCTL yuv %08x/%08x/%08x/%08x/%08x/%08x/%08x/%08x\n",
				readl_relaxed(raw_dev->yuv_base + 0x000),
				readl_relaxed(raw_dev->yuv_base + 0x004),
				readl_relaxed(raw_dev->yuv_base + 0x008),
				readl_relaxed(raw_dev->yuv_base + 0x00c),
				readl_relaxed(raw_dev->yuv_base + 0x010),
				readl_relaxed(raw_dev->yuv_base + 0x014),
				readl_relaxed(raw_dev->yuv_base + 0x018),
				readl_relaxed(raw_dev->yuv_base + 0x01c));

		if (p_regdump)
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-YUVDMA y=%08x/%08x sz=%08x/%08x/%08x u=%08x/%08x v=%08x/%08x ctl=%08x mod5=%08x\n",
				readl_relaxed(raw_dev->yuv_base + REG_YUVO_R1_BASE),
				readl_relaxed(raw_dev->yuv_base + REG_YUVO_R1_BASE_MSB),
				readl_relaxed(raw_dev->yuv_base + REG_YUVO_R1_BASE + 0x10),
				readl_relaxed(raw_dev->yuv_base + REG_YUVO_R1_BASE + 0x14),
				readl_relaxed(raw_dev->yuv_base + REG_YUVO_R1_BASE + 0x18),
				readl_relaxed(raw_dev->yuv_base + REG_YUVBO_R1_BASE),
				readl_relaxed(raw_dev->yuv_base + REG_YUVBO_R1_BASE_MSB),
				readl_relaxed(raw_dev->yuv_base + REG_YUVCO_R1_BASE),
				readl_relaxed(raw_dev->yuv_base + REG_YUVCO_R1_BASE_MSB),
				readl_relaxed(raw_dev->yuv_base + REG_CTL_EN),
				readl_relaxed(raw_dev->yuv_base + REG_CTL_MOD5_EN));

		if (p_regdump)
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-YUVCON Y %08x/%08x/%08x U %08x/%08x/%08x V %08x/%08x/%08x fbcsel=%08x pak=%08x\n",
				readl_relaxed(raw_dev->yuv_base + 0x4200 + 0x1c),
				readl_relaxed(raw_dev->yuv_base + 0x4200 + 0x20),
				readl_relaxed(raw_dev->yuv_base + 0x4200 + 0x24),
				readl_relaxed(raw_dev->yuv_base + 0x42b0 + 0x1c),
				readl_relaxed(raw_dev->yuv_base + 0x42b0 + 0x20),
				readl_relaxed(raw_dev->yuv_base + 0x42b0 + 0x24),
				readl_relaxed(raw_dev->yuv_base + 0x4360 + 0x1c),
				readl_relaxed(raw_dev->yuv_base + 0x4360 + 0x20),
				readl_relaxed(raw_dev->yuv_base + 0x4360 + 0x24),
				readl_relaxed(raw_dev->yuv_base + 0x0a0),
				readl_relaxed(raw_dev->yuv_base + 0x0cc0));

		/*
		 * NOTE: an IRQ-side copy of the CAM_YUV scratch into the V4L2 vbuf was
		 * tried here (p_yuv_copy==2) and has been REMOVED as unsafe.  It
		 * cached vb2_plane_vaddr() values in a ring, and the threaded IRQ can
		 * still fire while the stream tears down, so the memcpy wrote into
		 * buffers whose pages were already freed:
		 *   "Unable to handle kernel paging request", WnR=1,
		 *   pc=__pi_memcpy_generic, lr=mtk_thread_irq_raw, on irq/NN-1a03000.
		 * A safe version must hold a buffer reference - copy in the frame-done
		 * path, where the buffer being handed back is known and still queued.
		 */

		if (p_findsrc && !rubens_findsrc_done) {
			u32 bv = (u32)(rubens_yuv_dma & 0xffffffff);
			u32 o;

			rubens_findsrc_done = true;
			for (o = 0; o < 0x8000; o += 4) {
				u32 v = readl_relaxed(raw_dev->base + o);

				if (v == bv)
					dev_info(raw_dev->dev, "RUBENS-SRC raw %05x = %08x\n", o, v);
				v = readl_relaxed(raw_dev->yuv_base + o);
				if (v == bv)
					dev_info(raw_dev->dev, "RUBENS-SRC yuv %05x = %08x\n", o, v);
			}
		}

		if (p_regdump)
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-BUF yuv va=%px iova=%pad w=%08x/%08x/%08x | stats va=%px iova=%pad w=%08x/%08x/%08x\n",
				rubens_yuv_va, &rubens_yuv_dma,
				rubens_yuv_va ? ((u32 *)rubens_yuv_va)[0] : 0,
				rubens_yuv_va ? ((u32 *)rubens_yuv_va)[1] : 0,
				rubens_yuv_va ? ((u32 *)rubens_yuv_va)[2] : 0,
				rubens_stats_va, &rubens_stats_dma,
				rubens_stats_va ? ((u32 *)rubens_stats_va)[0] : 0,
				rubens_stats_va ? ((u32 *)rubens_stats_va)[1] : 0,
				rubens_stats_va ? ((u32 *)rubens_stats_va)[2] : 0);

		if (p_regdump && p_imgo) {
			char probe[160];
			u32 dbg_len, dbg_chk, dbg_load, dbg_pix_tmp, dbg_pix;
			u32 dbg_fifo1, dbg_fifo3;
			u32 dbg_fho_len, dbg_aaho_len, dbg_pdo_len;
			u32 dbg_aaho_hi, dbg_aaho_pix;

			/* ORIDMA command counters for the IMGO plane:
			 * 0xAB = {len-cnt, dle-cnt}, 0x119 = state checksum.
			 * Also sample pixel/FIFO counters to distinguish an empty
			 * input path from a stalled DMA engine.
			 */
			writel(0xab, raw_dev->base + 0x4070);
			dbg_len = readl(raw_dev->base + 0x4074);
			writel(0xac, raw_dev->base + 0x4070);
			dbg_load = readl(raw_dev->base + 0x4074);
			writel(0x219, raw_dev->base + 0x4070);
			dbg_pix_tmp = readl(raw_dev->base + 0x4074);
			writel(0x319, raw_dev->base + 0x4070);
			dbg_pix = readl(raw_dev->base + 0x4074);
			writel(0x10719, raw_dev->base + 0x4070);
			dbg_fifo1 = readl(raw_dev->base + 0x4074);
			writel(0x30719, raw_dev->base + 0x4070);
			dbg_fifo3 = readl(raw_dev->base + 0x4074);
			writel(0x119, raw_dev->base + 0x4070);
			dbg_chk = readl(raw_dev->base + 0x4074);

			/* Statistics DMA (FHO/AAHO/PDO) counters: prove whether the
			 * raw pipeline processes pixels at all.
			 * 0xAD/0xAF/0xB1 = {len-cnt,dle-cnt} for fho/aaho/pdo,
			 * 0x1B = aaho 32-bit hi, 0x21B = aaho line_pix_cnt_tmp.
			 */
			writel(0xAD, raw_dev->base + 0x4070);
			dbg_fho_len = readl(raw_dev->base + 0x4074);
			writel(0xAF, raw_dev->base + 0x4070);
			dbg_aaho_len = readl(raw_dev->base + 0x4074);
			writel(0xB1, raw_dev->base + 0x4070);
			dbg_pdo_len = readl(raw_dev->base + 0x4074);
			writel(0x1B, raw_dev->base + 0x4070);
			dbg_aaho_hi = readl(raw_dev->base + 0x4074);
			writel(0x21B, raw_dev->base + 0x4070);
			dbg_aaho_pix = readl(raw_dev->base + 0x4074);

			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-IMGOFLOW len=%08x load=%08x pix_tmp=%08x pix=%08x fifo1=%08x fifo3=%08x\n",
				dbg_len, dbg_load, dbg_pix_tmp, dbg_pix,
				dbg_fifo1, dbg_fifo3);
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-STREAM fho=%08x aaho=%08x pdo=%08x aaho_hi=%08x aaho_pix=%08x path=%08x dcif=%08x aao_fbc=%08x\n",
				dbg_fho_len, dbg_aaho_len, dbg_pdo_len,
				dbg_aaho_hi, dbg_aaho_pix,
				readl(raw_dev->base + REG_TG_PATH_CFG),
				readl(raw_dev->base + REG_TG_DCIF_CTL),
				readl(raw_dev->base + 0x4a44));

			rubens_imgo_probe(raw_dev, probe, sizeof(probe));
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-IMGO t=%d base=%08x/%x ofst=%08x xsize=%08x ysize=%08x stride=%08x conv=%08x con0=%08x err=%08x pak=%08x fbc=%08x/%08x ctl_en=%08x len=%08x chk=%08x | %s\n",
				irq_info.irq_type,
				readl_relaxed(raw_dev->base + 0x4880),
				readl_relaxed(raw_dev->base + 0x4884),
				readl_relaxed(raw_dev->base + 0x4888),
				readl_relaxed(raw_dev->base + 0x4890),
				readl_relaxed(raw_dev->base + 0x4894),
				readl_relaxed(raw_dev->base + 0x4898),
				readl_relaxed(raw_dev->base + 0x489c),
				readl_relaxed(raw_dev->base + 0x48a0),
				readl_relaxed(raw_dev->base + 0x48b4),
				readl_relaxed(raw_dev->base + 0x0cc0),
				readl_relaxed(raw_dev->base + 0x2c00),
				readl_relaxed(raw_dev->base + 0x2c04),
				readl_relaxed(raw_dev->base + REG_CTL_EN),
				dbg_len, dbg_chk,
				probe);
		}

		/* CAM-side interrupt latches: raw(int0) + dmao/drop/overflow/int6/7.
		 * All zero means no CAM-side event ever latched, i.e. the seninf ->
		 * CAM path never delivered a frame at all. */
		if (p_regdump && p_cammux_dump) {
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-INTSTAT int1=%08x int2=%08x int3=%08x int4=%08x int5=%08x int6=%08x int7=%08x cg=%08x rst=%08x\n",
				readl_relaxed(raw_dev->base + 0x0104),
				readl_relaxed(raw_dev->base + 0x0114),
				readl_relaxed(raw_dev->base + 0x0124),
				readl_relaxed(raw_dev->base + 0x0134),
				readl_relaxed(raw_dev->base + 0x0144),
				readl_relaxed(raw_dev->base + 0x0154),
				readl_relaxed(raw_dev->base + 0x0164),
				readl_relaxed(raw_dev->cam->base + REG_CAMSYS_CG_CON),
				readl_relaxed(raw_dev->cam->base + REG_CAMSYS_SW_RST));
		}

		/* Full DMA command/traffic counters: which SMI port actually
		 * sees data.  0xA0..0xB7 {len,dle}/{load,bvalid}, ULC
		 * cmd_data_cnt 0x511.., frame seq, CTL_START/SW_CTL. */
		if (p_regdump && p_cammux_dump) {
			u32 dbg_port;
			static const u32 ori_ports[] = {
				0xA0, 0xA2, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9,
				0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF, 0xB0,
				0xB1, 0xB2, 0xB3, 0xB4, 0xB5, 0xB6, 0xB7 };
			static const u32 ulc_ports[] = {
				0x511, 0x512, 0x513, 0x516, 0x518, 0x51F,
				0x520, 0x521, 0x522, 0x523, 0x528 };
			unsigned int j;
			char ori_buf[7 * ARRAY_SIZE(ori_ports)];
			char ulc_buf[7 * ARRAY_SIZE(ulc_ports)];
			int n;

			n = 0;
			for (j = 0; j < ARRAY_SIZE(ori_ports); j++) {
				writel(ori_ports[j], raw_dev->base + 0x4070);
				n += scnprintf(ori_buf + n, sizeof(ori_buf) - n,
					       " %x=%x", ori_ports[j],
					       readl(raw_dev->base + 0x4074));
			}
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-ORI%s\n", ori_buf);

			n = 0;
			for (j = 0; j < ARRAY_SIZE(ulc_ports); j++) {
				writel(ulc_ports[j], raw_dev->base + 0x4070);
				n += scnprintf(ulc_buf + n, sizeof(ulc_buf) - n,
					       " %x=%x", ulc_ports[j],
					       readl(raw_dev->base + 0x4074));
			}
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-ULC%s\n", ulc_buf);

			writel(0x119, raw_dev->base + 0x4070);
			dbg_port = readl(raw_dev->base + 0x4074);
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-FSEQ seq=%08x swctl=%08x ctlstart=%08x imgo_chksum=%08x\n",
				readl_relaxed(raw_dev->base + REG_FRAME_SEQ_NUM),
				readl_relaxed(raw_dev->base + REG_CTL_SW_CTL),
				readl_relaxed(raw_dev->base + 0x00b0),
				dbg_port);
		}

		/* seninf side: CAM_MUX PCSR/gcsr.  A healthy RAW route shows
		 * CTRL.EN(b7) set and CHK_RES counting up; CTRL==0 means the mux for
		 * this CAM was never enabled (routing/pad2cam problem). */
		if (p_regdump && p_cammux_dump) {
			u32 c[8], r[8], gc[4];
			int m;

			if (!rubens_seninf_if)
				rubens_seninf_if = ioremap(0x1a010000, 0x1000);
			if (rubens_seninf_if) {
				for (m = 0; m < 8; m++) {
					c[m] = readl_relaxed(rubens_seninf_if + 0x400 + 0x20 * m);
					r[m] = readl_relaxed(rubens_seninf_if + 0x400 + 0x20 * m + 0x18);
				}
				for (m = 0; m < 4; m++)
					gc[m] = readl_relaxed(rubens_seninf_if + 0x300 + 0x4 * m);
				dev_info_ratelimited(raw_dev->dev,
					"RUBENS-CAMMUX gcsr=%08x/%08x/%08x/%08x ctl=%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x\n",
					gc[0], gc[1], gc[2], gc[3],
					c[0], c[1], c[2], c[3], c[4], c[5], c[6], c[7]);
				dev_info_ratelimited(raw_dev->dev,
					"RUBENS-CAMMUXCHK res=%08x,%08x,%08x,%08x,%08x,%08x,%08x,%08x\n",
					r[0], r[1], r[2], r[3], r[4], r[5], r[6], r[7]);
			}
		}

		if (p_regdump && p_yuv) {
			char yprobe[256];

			rubens_yuv_probe_data(raw_dev, yprobe, sizeof(yprobe));
			dev_info_ratelimited(raw_dev->dev, "RUBENS-YUVDAT %s\n", yprobe);
		}

		if (p_regdump && p_yuv && rubens_yuv_va) {
			u32 *yp = rubens_yuv_va;
			u32 ysum = 0;
			int k, ynz = 0;

			for (k = 0; k < 1024; k++) {
				if (yp[k])
					ynz++;
				ysum += yp[k];
			}
			dev_info_ratelimited(raw_dev->dev,
				"RUBENS-YUV t=%d nz=%d/1024 csum=%08x w0=%08x/%08x/%08x/%08x\n",
				irq_info.irq_type, ynz, ysum,
				yp[0], yp[1], yp[2], yp[3]);
			if (p_regdump) {
				char yregs[1400];

				rubens_yuv_probe_regs(raw_dev, yregs, sizeof(yregs));
				dev_info_ratelimited(raw_dev->dev,
					"RUBENS-YUVDMA %s\n", yregs);
			}
		}

		/* RUBENS: one-shot dump of every CAM_YUV ORIDMA channel after the
		 * composed CQ has been applied. The CAM_YUV block writing past
		 * its buffer corrupts the display framebuffer without raising an
		 * IOMMU fault (the write lands in mapped memory), so the
		 * programmed base/xsize/ysize is the only evidence - and it is
		 * not reachable with p_regdump+p_yuv because p_yuv replays the
		 * page-5 table.
		 */
		/* Only from frame 3 on: the first IRQs can fire before the composed
		 * CQ has been applied, which is why yuv_base+0x4a40 read 0 while the
		 * CQ carried a base for it. Reading after a few frames guarantees we
		 * dump the applied state.
		 */
		if (p_sofdump && rubens_yuv_probe_left > 0 &&
		    irq_info.frame_idx_inner >= 3) {
			char yregs[1400];
			char rregs[900];

			rubens_yuv_probe_left--;
			rubens_yuv_probe_regs(raw_dev, yregs, sizeof(yregs));
			rubens_raw_dma_probe(raw_dev, rregs, sizeof(rregs));
			dev_info(raw_dev->dev, "RUBENS-RAWDMA f%u t%u %s\n",
				 irq_info.frame_idx_inner, irq_info.irq_type, rregs);
			dev_info(raw_dev->dev, "RUBENS-YUVDMA f%u t%u %s\n",
				 irq_info.frame_idx_inner, irq_info.irq_type, yregs);
		}

		/* error case */
		if (unlikely(irq_info.irq_type == (1 << CAMSYS_IRQ_ERROR))) {
			raw_handle_error(raw_dev, &irq_info);
			continue;
		}

		/* normal case */

		/* inform interrupt information to camsys controller */
		mtk_camsys_isr_event(raw_dev->cam,
				     CAMSYS_ENGINE_RAW, raw_dev->id,
				     &irq_info);

		if (p_thr_tm && _t0) {
			static u64 _sum_loop, _max_loop;
			static unsigned int _n;

			u64 dt = ktime_to_ns(ktime_sub(ktime_get(), _t0));

			_sum_loop += dt;
			if (dt > _max_loop)
				_max_loop = dt;
			if ((++_n % 30) == 0) {
				dev_info(raw_dev->dev,
					 "RUBENS-THRTM n=%u avg_us=%llu max_us=%llu\n",
					 _n, div_u64(_sum_loop, _n) / 1000,
					 _max_loop / 1000);
				_sum_loop = 0;
				_max_loop = 0;
				_n = 0;
			}
		}

		/* Round 29 (plan A): per-frame CQ handshake.  Runs after the
		 * dispatch above, so apply_cq() has already refreshed the
		 * table if a composed buffer was available, and then rings the
		 * doorbell again: one START per frame instead of two per
		 * stream. */
		if (p_cq_rearm && rubens_last_cq_main &&
		    irq_info.irq_type == (1 << CAMSYS_IRQ_FRAME_START)) {
			u32 int6_before = readl_relaxed(raw_dev->base +
							REG_CTL_RAW_INT6_STAT);

			writel(CAMCTL_CQ_THR0_DONE_ST,
			       raw_dev->base + REG_CTL_RAW_INT6_STAT);
			writel(CQ_THR0_MODE_IMMEDIATE | CQ_THR0_EN,
			       raw_dev->base + REG_CQ_THR0_CTL);
			writel(CQ_THR0_MODE_IMMEDIATE | CQ_THR0_EN,
			       raw_dev->base + REG_CQ_SUB_THR0_CTL);
			writel(CAMCTL_CQ_THR0_DONE_ST,
			       raw_dev->base + REG_CTL_RAW_INT6_EN);
			wmb();
			writel(CTL_CQ_THR0_START,
			       raw_dev->base + REG_CTL_START);
			wmb();
			rubens_cq_rearm_cnt++;
			/* Round 33b: re-arm the TG shadow page right after each
			 * per-frame CQ trigger.  Vendor arms the TG DB once per
			 * stream in stream_on(); on this port stream_on() is
			 * unreachable, so the doorbell edge is replayed here.
			 * Ordered after the CQ trigger so the pixel config of
			 * this pass is already latched when TG re-arms.
			 */
			if (p_tgdb_rearm) {
				enable_tg_db(raw_dev, 0);
				enable_tg_db(raw_dev, 1);
				toggle_db(raw_dev);
				if (rubens_cq_rearm_cnt <= 40)
					dev_info(raw_dev->dev,
						 "RUBENS-TGDB-REARM n=%u path_cfg=%08x misc=%08x\n",
						 rubens_cq_rearm_cnt,
						 readl_relaxed(raw_dev->base +
							       REG_TG_PATH_CFG),
						 readl_relaxed(raw_dev->base +
							       REG_CTL_MISC));
			}
			if (rubens_cq_rearm_cnt <= 40)
				dev_info(raw_dev->dev,
					 "RUBENS-CQREARM n=%u base=0x%llx size=%u int6_before=0x%x int6_after=0x%x ctl=0x%x cq_en=0x%x\n",
					 rubens_cq_rearm_cnt,
					 (u64)rubens_last_cq_main,
					 rubens_last_cq_size,
					 int6_before,
					 readl_relaxed(raw_dev->base +
						       REG_CTL_RAW_INT6_STAT),
					 readl_relaxed(raw_dev->base +
						       REG_CQ_THR0_CTL),
					 readl_relaxed(raw_dev->base +
						       REG_CQ_EN));
		}

		/* Round 22: second snapshot AFTER dispatch.  The "pre" dump
		 * fires before apply_cq ever runs, so the inner page printed
		 * in rounds 19-21 could not show what the CQ engine latched;
		 * this one runs once apply_cq has executed for this frame. */
		if (p_page_dump_post > 0 &&
		    irq_info.irq_type == (1 << CAMSYS_IRQ_FRAME_START) &&
		    ++page_dump_post_seen == p_page_dump_post)
			rubens_snap_pages(raw_dev, "post");

		/* Round 32: read-only P1 handshake visibility (debug port only). */
		if (p_dbgport > 0 &&
		    irq_info.irq_type == (1 << CAMSYS_IRQ_FRAME_START) &&
		    rubens_dbg_cnt < (unsigned int)p_dbgport) {
			if (!rubens_dbg_work_inited) {
				INIT_WORK(&rubens_dbg_work, rubens_dbgport_work_fn);
				rubens_dbg_work_inited = true;
			}
			rubens_dbg_cnt++;
			rubens_dbg_dev = raw_dev;
			schedule_work(&rubens_dbg_work);
		}

		/* Round 35: intra-frame REQ/RDY trace (read-only). */
		if (p_reqtrace > 0 &&
		    irq_info.irq_type == (1 << CAMSYS_IRQ_FRAME_START) &&
		    ++rubens_rt_seen == (unsigned int)p_reqtrace) {
			if (!rubens_rt_inited) {
				INIT_DELAYED_WORK(&rubens_rt_work,
						  rubens_reqtrace_work_fn);
				rubens_rt_inited = true;
			}
			rubens_rt_dev = raw_dev;
			schedule_delayed_work(&rubens_rt_work, msecs_to_jiffies(5));
		}
	}

	return IRQ_HANDLED;
}

void raw_irq_handle_tg_grab_err(struct mtk_raw_device *raw_dev,
				int dequeued_frame_seq_no)
{
	struct mtk_cam_ctx *ctx;
	struct mtk_cam_request_stream_data *s_data;
	int val, val2;
	unsigned int inner_val, tg_full_sel;

	val = readl_relaxed(raw_dev->base + REG_TG_PATH_CFG);
	inner_val = readl_relaxed(raw_dev->base_inner + REG_TG_PATH_CFG);
	val = val | TG_TG_FULL_SEL;
	writel_relaxed(val, raw_dev->base + REG_TG_PATH_CFG);
	writel_relaxed(val, raw_dev->base_inner + REG_TG_PATH_CFG);
	wmb(); /* TBC */
	val2 = readl_relaxed(raw_dev->base + REG_TG_SEN_MODE);
	val2 = val2 | TG_CMOS_RDY_SEL;
	writel_relaxed(val2, raw_dev->base + REG_TG_SEN_MODE);
	wmb(); /* TBC */

	dev_info_ratelimited(raw_dev->dev,
		"%d Grab_Err [Outter] TG PATHCFG/SENMODE FRMSIZE/R GRABPXL/LIN:%x/%x %x/%x %x/%x\n",
		dequeued_frame_seq_no,
		readl_relaxed(raw_dev->base + REG_TG_PATH_CFG),
		readl_relaxed(raw_dev->base + REG_TG_SEN_MODE),
		readl_relaxed(raw_dev->base + REG_TG_FRMSIZE_ST),
		readl_relaxed(raw_dev->base + REG_TG_FRMSIZE_ST_R),
		readl_relaxed(raw_dev->base + REG_TG_SEN_GRAB_PXL),
		readl_relaxed(raw_dev->base + REG_TG_SEN_GRAB_LIN));
	dev_info_ratelimited(raw_dev->dev,
		"%d Grab_Err [Inner] TG PATHCFG/SENMODE FRMSIZE/R GRABPXL/LIN:%x/%x %x/%x %x/%x\n",
		dequeued_frame_seq_no,
		readl_relaxed(raw_dev->base_inner + REG_TG_PATH_CFG),
		readl_relaxed(raw_dev->base_inner + REG_TG_SEN_MODE),
		readl_relaxed(raw_dev->base_inner + REG_TG_FRMSIZE_ST),
		readl_relaxed(raw_dev->base_inner + REG_TG_FRMSIZE_ST_R),
		readl_relaxed(raw_dev->base_inner + REG_TG_SEN_GRAB_PXL),
		readl_relaxed(raw_dev->base_inner + REG_TG_SEN_GRAB_LIN));

	ctx = mtk_cam_find_ctx(raw_dev->cam, &raw_dev->pipeline->subdev.entity);
	if (!ctx) {
		dev_info(raw_dev->dev, "%s: cannot find ctx\n", __func__);
		return;
	}

	s_data = mtk_cam_get_req_s_data(ctx, ctx->stream_id, dequeued_frame_seq_no);
	if (s_data) {
		mtk_cam_debug_seninf_dump(s_data);
		tg_full_sel = ((inner_val & TG_FULLSEL_BIT_MASK) >> 15);

		if (tg_full_sel == 1)
			mtk_cam_req_dump(s_data, MTK_CAM_REQ_DUMP_CHK_DEQUEUE_FAILED,
					"TG Grab Err", false);
		else
			dev_info(raw_dev->dev, "tg_full_sel 0x%x\n", __func__, tg_full_sel);
	} else {
		dev_info(raw_dev->dev,
			 "%s: req(%d) can't be found for seninf dump\n",
			 __func__, dequeued_frame_seq_no);
	}

}

void raw_irq_handle_dma_err(struct mtk_raw_device *raw_dev, int dequeued_frame_seq_no)
{
	dev_info(raw_dev->dev,
			 "%s: dequeued_frame_seq_no %d\n",
			 __func__, dequeued_frame_seq_no);
	mtk_cam_raw_dump_dma_err_st(raw_dev->dev, raw_dev->base);
	mtk_cam_yuv_dump_dma_err_st(raw_dev->dev, raw_dev->yuv_base);

	if (raw_dev->pipeline->feature_active)
		mtk_cam_dump_dma_debug(raw_dev->dev,
				       raw_dev->base + CAMDMATOP_BASE,
				       "RAWI_R2",
				       dbg_RAWI_R2, ARRAY_SIZE(dbg_RAWI_R2));

	if (raw_dev->pipeline->pde_config.pde_info[CAM_SET_CTRL].pd_table_offset) {
		dev_info_ratelimited(raw_dev->dev,
				     "TG_FRMSIZE_ST:%x,TG_FRMSIZE_ST_R:%x\n",
				     readl_relaxed(raw_dev->base + 0x0738),
				     readl_relaxed(raw_dev->base + 0x076c));

		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->base + CAMDMATOP_BASE,
				       "PDO_R1", dbg_PDO_R1, ARRAY_SIZE(dbg_PDO_R1));
		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->base + CAMDMATOP_BASE,
				       "PDI_R1", dbg_PDI_R1, ARRAY_SIZE(dbg_PDI_R1));
	}
	/*
	 * mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->base + CAMDMATOP_BASE,
	 *                        "IMGO_R1", dbg_IMGO_R1, ARRAY_SIZE(dbg_IMGO_R1));
	 */
}

static void raw_irq_handle_tg_overrun_err(struct mtk_raw_device *raw_dev,
					  int dequeued_frame_seq_no)
{
	struct mtk_cam_ctx *ctx;
	struct mtk_cam_request_stream_data *s_data;
	int val, val2;
	unsigned int inner_val, tg_full_sel;

	val = readl_relaxed(raw_dev->base + REG_TG_PATH_CFG);
	inner_val = readl_relaxed(raw_dev->base_inner + REG_TG_PATH_CFG);
	val = val | TG_TG_FULL_SEL;
	writel_relaxed(val, raw_dev->base + REG_TG_PATH_CFG);
	writel_relaxed(val, raw_dev->base_inner + REG_TG_PATH_CFG);
	wmb(); /* for dbg dump register */

	val2 = readl_relaxed(raw_dev->base + REG_TG_SEN_MODE);
	val2 = val2 | TG_CMOS_RDY_SEL;
	writel_relaxed(val2, raw_dev->base + REG_TG_SEN_MODE);
	wmb(); /* for dbg dump register */

	dev_info(raw_dev->dev,
		 "%d Overrun_Err [Outter] TG PATHCFG/SENMODE FRMSIZE/R GRABPXL/LIN:%x/%x %x/%x %x/%x\n",
		 dequeued_frame_seq_no,
		 readl_relaxed(raw_dev->base + REG_TG_PATH_CFG),
		 readl_relaxed(raw_dev->base + REG_TG_SEN_MODE),
		 readl_relaxed(raw_dev->base + REG_TG_FRMSIZE_ST),
		 readl_relaxed(raw_dev->base + REG_TG_FRMSIZE_ST_R),
		 readl_relaxed(raw_dev->base + REG_TG_SEN_GRAB_PXL),
		 readl_relaxed(raw_dev->base + REG_TG_SEN_GRAB_LIN));
	dev_info(raw_dev->dev,
		 "%d Overrun_Err [Inner] TG PATHCFG/SENMODE FRMSIZE/R GRABPXL/LIN:%x/%x %x/%x %x/%x\n",
		 dequeued_frame_seq_no,
		 readl_relaxed(raw_dev->base_inner + REG_TG_PATH_CFG),
		 readl_relaxed(raw_dev->base_inner + REG_TG_SEN_MODE),
		 readl_relaxed(raw_dev->base_inner + REG_TG_FRMSIZE_ST),
		 readl_relaxed(raw_dev->base_inner + REG_TG_FRMSIZE_ST_R),
		 readl_relaxed(raw_dev->base_inner + REG_TG_SEN_GRAB_PXL),
		 readl_relaxed(raw_dev->base_inner + REG_TG_SEN_GRAB_LIN));
	dev_info(raw_dev->dev,
		 "REQ RAW/2/3 DMA/2:%08x/%08x/%08x/%08x/%08x\n",
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD_REQ_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD2_REQ_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD3_REQ_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD5_REQ_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD6_REQ_STAT));
	dev_info(raw_dev->dev,
		 "RDY RAW/2/3 DMA/2:%08x/%08x/%08x/%08x/%08x\n",
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD_RDY_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD2_RDY_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD3_RDY_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD5_RDY_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD6_RDY_STAT));
	dev_info(raw_dev->dev,
		 "REQ YUV/2/3/4 WDMA:%08x/%08x/%08x/%08x/%08x\n",
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD_REQ_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD2_REQ_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD3_REQ_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD4_REQ_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD5_REQ_STAT));
	dev_info(raw_dev->dev,
		 "RDY YUV/2/3/4 WDMA:%08x/%08x/%08x/%08x/%08x\n",
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD_RDY_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD2_RDY_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD3_RDY_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD4_RDY_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD5_RDY_STAT));

	ctx = mtk_cam_find_ctx(raw_dev->cam, &raw_dev->pipeline->subdev.entity);
	if (!ctx) {
		dev_info(raw_dev->dev, "%s: cannot find ctx\n", __func__);
		return;
	}

	/* TODO: check if we tried recover the error before we dump */

	s_data = mtk_cam_get_req_s_data(ctx, ctx->stream_id, dequeued_frame_seq_no);
	if (s_data) {
		/**
		 * Enable the dump manually if needed.
		 * mtk_cam_req_dump() already call mtk_cam_seninf_dump()
		 * in a delayed work if no P1 done comes.
		 */
		if (0 && raw_dev->sof_count > 3)
			mtk_cam_debug_seninf_dump(s_data);

		tg_full_sel = ((inner_val & TG_FULLSEL_BIT_MASK) >> 15);
		if (tg_full_sel == 1)
			mtk_cam_req_dump(s_data, MTK_CAM_REQ_DUMP_CHK_DEQUEUE_FAILED,
					"TG Overrun Err", true);
		else
			dev_info(raw_dev->dev, "tg_full_sel 0x%x:\n", __func__, tg_full_sel);
	} else {
		dev_info(raw_dev->dev, "%s: req(%d) can't be found for dump\n",
			__func__, dequeued_frame_seq_no);
		if (0 && raw_dev->sof_count > 3 && ctx->seninf)
			mtk_cam_seninf_dump(ctx->seninf, (u32)dequeued_frame_seq_no);
	}
}

static int mtk_raw_pm_suspend_prepare(struct mtk_raw_device *dev)
{
	u32 val;
	int ret;

	dev_dbg(dev->dev, "- %s\n", __func__);

	if (pm_runtime_suspended(dev->dev))
		return 0;

	/* Disable ISP's view finder and wait for TG idle */
	dev_dbg(dev->dev, "cam suspend, disable VF\n");
	val = readl(dev->base + REG_TG_VF_CON);
	writel(val & (~TG_VFDATA_EN), dev->base + REG_TG_VF_CON);
	ret = readl_poll_timeout_atomic(dev->base + REG_TG_INTER_ST, val,
					(val & TG_CAM_CS_MASK) == TG_IDLE_ST,
					USEC_PER_MSEC, MTK_RAW_STOP_HW_TIMEOUT);
	if (ret)
		dev_dbg(dev->dev, "can't stop HW:%d:0x%x\n", ret, val);

	/* Disable CMOS */
	val = readl(dev->base + REG_TG_SEN_MODE);
	writel(val & (~TG_SEN_MODE_CMOS_EN), dev->base + REG_TG_SEN_MODE);

	/* Force ISP HW to idle */
	ret = pm_runtime_force_suspend(dev->dev);
	return ret;
}

static int mtk_raw_pm_post_suspend(struct mtk_raw_device *dev)
{
	u32 val;
	int ret;

	dev_dbg(dev->dev, "- %s\n", __func__);

	if (pm_runtime_suspended(dev->dev))
		return 0;

	/* Force ISP HW to resume */
	ret = pm_runtime_force_resume(dev->dev);
	if (ret)
		return ret;

	/* Enable CMOS */
	dev_dbg(dev->dev, "cam resume, enable CMOS/VF\n");
	val = readl(dev->base + REG_TG_SEN_MODE);
	writel(val | TG_SEN_MODE_CMOS_EN, dev->base + REG_TG_SEN_MODE);

	/* Enable VF */
	val = readl(dev->base + REG_TG_VF_CON);
	writel(val | TG_VFDATA_EN, dev->base + REG_TG_VF_CON);

	return 0;
}

static int raw_pm_notifier(struct notifier_block *nb,
							unsigned long action, void *data)
{
	struct mtk_raw_device *raw_dev =
			container_of(nb, struct mtk_raw_device, pm_notifier);

	switch (action) {
	case PM_SUSPEND_PREPARE:
		mtk_raw_pm_suspend_prepare(raw_dev);
		break;
	case PM_POST_SUSPEND:
		mtk_raw_pm_post_suspend(raw_dev);
		break;
	default:
		break;
	}

	return NOTIFY_OK;
}

static int mtk_raw_of_probe(struct platform_device *pdev,
			    struct mtk_raw_device *raw)
{
	struct device *dev = &pdev->dev;
	struct platform_device *larb_pdev;
	struct device_node *larb_node;
	struct device_link *link;
	struct resource *res;
	unsigned int i;
	int clks, larbs, ret;

	ret = of_property_read_u32(dev->of_node, "mediatek,cam-id",
				   &raw->id);
	if (ret) {
		dev_dbg(dev, "missing camid property\n");
		return ret;
	}

	if (dma_set_mask_and_coherent(dev, DMA_BIT_MASK(34)))
		dev_info(dev, "%s: No suitable DMA available\n", __func__);

	if (!dev->dma_parms) {
		dev->dma_parms =
			devm_kzalloc(dev, sizeof(*dev->dma_parms), GFP_KERNEL);
		if (!dev->dma_parms)
			return -ENOMEM;
	}

	if (dev->dma_parms)
		dma_set_max_seg_size(dev, UINT_MAX);

	/* base outer register */
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "base");
	if (!res) {
		dev_info(dev, "failed to get mem\n");
		return -ENODEV;
	}

	raw->base = devm_ioremap_resource(dev, res);
	if (IS_ERR(raw->base)) {
		dev_dbg(dev, "failed to map register base\n");
		return PTR_ERR(raw->base);
	}

	/* base inner register */
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "inner_base");
	if (!res) {
		dev_dbg(dev, "failed to get mem\n");
		return -ENODEV;
	}

	raw->base_inner = devm_ioremap_resource(dev, res);
	if (IS_ERR(raw->base_inner)) {
		dev_dbg(dev, "failed to map register inner base\n");
		return PTR_ERR(raw->base_inner);
	}

	/* will be assigned later */
	raw->yuv_base = NULL;

	raw->irq = platform_get_irq(pdev, 0);
	if (raw->irq < 0) {
		dev_dbg(dev, "failed to get irq\n");
		return -ENODEV;
	}

	ret = devm_request_threaded_irq(dev, raw->irq,
					mtk_irq_raw,
					mtk_thread_irq_raw,
					0, dev_name(dev), raw);
	if (ret) {
		dev_dbg(dev, "failed to request irq=%d\n", raw->irq);
		return ret;
	}
	dev_dbg(dev, "registered irq=%d\n", raw->irq);

	disable_irq(raw->irq);

	clks = of_count_phandle_with_args(pdev->dev.of_node, "clocks",
			"#clock-cells");

	raw->num_clks = (clks == -ENOENT) ? 0:clks;
	dev_info(dev, "clk_num:%d\n", raw->num_clks);

	if (raw->num_clks) {
		raw->clks = devm_kcalloc(dev, raw->num_clks, sizeof(*raw->clks),
					 GFP_KERNEL);
		if (!raw->clks)
			return -ENOMEM;
	}

	for (i = 0; i < raw->num_clks; i++) {
		raw->clks[i] = of_clk_get(pdev->dev.of_node, i);
		if (IS_ERR(raw->clks[i])) {
			dev_info(dev, "failed to get clk %d\n", i);
			return -ENODEV;
		}
	}

	larbs = of_count_phandle_with_args(
					pdev->dev.of_node, "mediatek,larbs", NULL);
	dev_info(dev, "larb_num:%d\n", larbs);
	if (larbs < 0)	/* K50 port fix: of_count_phandle_with_args() returns
			 * -ENOENT when "mediatek,larbs" is absent, but the loop
			 * counter below is `unsigned int i`, so the comparison
			 * turns -2 into 4294967294 and probe spins printing
			 * "failed to get larb id" forever.  Clamp the count.
			 */
		larbs = 0;

	raw->larb_pdev = NULL;
	for (i = 0; i < larbs; i++) {
		larb_node = of_parse_phandle(
					pdev->dev.of_node, "mediatek,larbs", i);
		if (!larb_node) {
			dev_info(dev, "failed to get larb id\n");
			continue;
		}

		larb_pdev = of_find_device_by_node(larb_node);
		if (WARN_ON(!larb_pdev)) {
			of_node_put(larb_node);
			dev_info(dev, "failed to get larb pdev\n");
			continue;
		}
		of_node_put(larb_node);

		link = device_link_add(&pdev->dev, &larb_pdev->dev,
						DL_FLAG_PM_RUNTIME | DL_FLAG_STATELESS);
		if (!link)
			dev_info(dev, "unable to link smi larb%d\n", i);
		else
			raw->larb_pdev = larb_pdev;
	}

#ifdef CONFIG_PM_SLEEP
	raw->pm_notifier.notifier_call = raw_pm_notifier;
	ret = register_pm_notifier(&raw->pm_notifier);
	if (ret) {
		dev_info(dev, "failed to register notifier block.\n");
		return ret;
	}
#endif
	return 0;
}

static int mtk_raw_sd_subscribe_event(struct v4l2_subdev *subdev,
				      struct v4l2_fh *fh,
				      struct v4l2_event_subscription *sub)
{
	switch (sub->type) {
	case V4L2_EVENT_FRAME_SYNC:
		return v4l2_event_subscribe(fh, sub, 0, NULL);
	case V4L2_EVENT_REQUEST_DRAINED:
		return v4l2_event_subscribe(fh, sub, 0, NULL);
	case V4L2_EVENT_EOS:
		return v4l2_event_subscribe(fh, sub, 0, NULL);
	case V4L2_EVENT_REQUEST_DUMPED:
		return v4l2_event_subscribe(fh, sub, 0, NULL);

	default:
		return -EINVAL;
	}
}

static int mtk_raw_available_resource(struct mtk_raw *raw)
{
	struct device *dev = raw->cam_dev;
	struct mtk_cam_device *cam_dev = dev_get_drvdata(dev);
	int res_status = 0;
	int i, j;

	for (i = 0; i < cam_dev->num_raw_drivers; i++) {
		struct mtk_raw_pipeline *pipe = raw->pipelines + i;

		for (j = 0; j < ARRAY_SIZE(raw->devs); j++) {
			if (pipe->enabled_raw & 1 << j)
				res_status |= 1 << j;
		}
	}
	dev_dbg(raw->cam_dev, "%s raw_status:0x%x Available Engine:A/B/C:%d/%d/%d\n",
		 __func__, res_status,
			!(res_status & (1 << MTKCAM_SUBDEV_RAW_0)),
			!(res_status & (1 << MTKCAM_SUBDEV_RAW_1)),
			!(res_status & (1 << MTKCAM_SUBDEV_RAW_2)));

	return res_status;
}

static int raw_stagger_select(struct mtk_cam_ctx *ctx,
			int raw_status,
			int pipe_hw_mode,
			struct mtk_raw_stagger_select *result)
{
	struct mtk_cam_device *cam = ctx->cam;
	struct cam_stagger_order stagger_order;
	struct cam_stagger_select stagger_select;
	struct mtk_cam_ctx *ctx_chk;
	int i, m;
	int stagger_ctx_num = 0, mode = 0;
	int stagger_plan = STAGGER_STREAM_PLAN_OTF_ALL;
	int stagger_order_mask[STAGGER_MAX_STREAM_NUM] = {0};
	int mask = 0x0;
	bool selected = false;

	stagger_order = stagger_mode_plan[stagger_plan];
	/* check how many stagger sensors are running, */
	/* this will affect the decision of which mode */
	/* to run for following stagger sensor         */
	for (i = 0;  i < cam->max_stream_num; i++) {
		ctx_chk = &cam->ctxs[i];
		if (ctx_chk != ctx && ctx_chk->streaming && mtk_cam_is_stagger(ctx_chk)) {
			for (m = 0; m < STAGGER_MAX_STREAM_NUM; m++) {
				mode = stagger_order.stagger_select[m].mode_decision;
				dev_info(cam->dev, "[%s:stagger check] i:%d/m:%d; mode:%d\n",
				__func__, i, m, mode);
				// TODO: hw_mode or hw_mode_pending
				if (mode == ctx_chk->pipe->hw_mode) {
					stagger_order_mask[m] = 1;
					break;
				}
			}
			stagger_ctx_num++;
		}
	}
	dev_info(cam->dev, "[%s:counter] num:%d; this ctx order is :%d (%d/%d/%d/%d)\n",
		__func__, stagger_ctx_num, stagger_ctx_num + 1,
		stagger_order_mask[0], stagger_order_mask[1],
		stagger_order_mask[2], stagger_order_mask[3]);

	/* check this ctx should use which raw_select_mask and mode */
	for (i = 0; i < stagger_ctx_num + 1; i++) {
		if (stagger_order_mask[i] == 0) {
			stagger_select = stagger_order.stagger_select[i];
			result->hw_mode = (pipe_hw_mode == HW_MODE_DEFAULT) ?
				stagger_select.mode_decision : pipe_hw_mode;
			dev_info(cam->dev, "[%s:plan:%d] raw_status 0x%x, stagger_select_raw_mask:0x%x hw mode:0x%x\n",
				__func__, i, raw_status, stagger_select.raw_select,
				result->hw_mode);
		}
	}

	result->enabled_raw = 0;
	for (m = MTKCAM_SUBDEV_RAW_0; m < RAW_PIPELINE_NUM; m++) {
		mask = 1 << m;
		if (stagger_select.raw_select & mask) { /*check stagger raw select mask*/
			if (!(raw_status & mask)) { /*check available raw select mask*/
				result->enabled_raw |= mask;
				selected = true;
				break;
			}
		} else {
			dev_info(cam->dev, "[%s:select] traversed current raw %d/0x%x, stagger_select_raw_mask:0x%x\n",
				__func__, m, mask, stagger_select.raw_select);
		}
	}

	return selected;
}

int mtk_cam_raw_stagger_select(struct mtk_cam_ctx *ctx,
			struct mtk_raw_pipeline *pipe, int raw_status)
{
	bool selected;
	struct mtk_raw_stagger_select result;

	selected = raw_stagger_select(ctx,
				raw_status,
				ctx->pipe->hw_mode,
				&result);

	ctx->pipe->hw_mode = result.hw_mode;
	ctx->pipe->hw_mode_pending = result.hw_mode;
	pipe->enabled_raw |= result.enabled_raw;

	return selected;
}

static int mtk_cam_s_data_raw_stagger_select(struct mtk_cam_request_stream_data *s_data,
			    int raw_status)
{
	struct mtk_cam_ctx *ctx;
	struct mtk_raw_pipeline *pipe;
	bool selected;
	struct mtk_raw_stagger_select *result;
	struct mtk_cam_req_raw_pipe_data *s_raw_pipe_data;

	ctx = mtk_cam_s_data_get_ctx(s_data);
	pipe = ctx->pipe;

	s_raw_pipe_data = mtk_cam_s_data_get_raw_pipe_data(s_data);
	if (!s_raw_pipe_data) {
		dev_info(ctx->cam->dev, "%s: failed to get raw_pipe_data (pipe:%d, seq:%d)\n",
			 __func__, s_data->pipe_id, s_data->frame_seq_no);
		return -EINVAL;
	}

	result = &s_raw_pipe_data->stagger_select;
	selected = raw_stagger_select(ctx,
				raw_status,
				pipe->hw_mode,
				result);

	ctx->pipe->hw_mode_pending = result->hw_mode;
	s_raw_pipe_data->enabled_raw |= result->enabled_raw;

	return selected;

}

int mtk_cam_s_data_raw_select(struct mtk_cam_request_stream_data *s_data,
			    struct mtkcam_ipi_input_param *cfg_in_param)
{
	struct mtk_cam_ctx *ctx;
	struct mtk_cam_device *cam;
	struct mtk_raw_pipeline *pipe;
	int raw_used = 0;
	bool selected = false;
	int feature;

	feature = mtk_cam_s_data_get_res_feature(s_data);
	ctx = mtk_cam_s_data_get_ctx(s_data);
	cam = ctx->cam;
	pipe = ctx->pipe;

	if (pipe->enabled_raw & MTKCAM_SUBDEV_RAW_MASK)
		raw_used = MTKCAM_SUBDEV_RAW_MASK & ~pipe->enabled_raw;
	else
		raw_used = mtk_raw_available_resource(pipe->raw);

	if (mtk_cam_feature_is_stagger(feature))
		selected = mtk_cam_s_data_raw_stagger_select(s_data, raw_used);

	mtk_raw_available_resource(pipe->raw);

	if (!selected)
		return -EINVAL;

	return 0;
}

int mtk_cam_raw_select(struct mtk_cam_ctx *ctx,
		       struct mtkcam_ipi_input_param *cfg_in_param)
{
	struct mtk_cam_device *cam = ctx->cam;
	struct mtk_raw_pipeline *pipe = ctx->pipe;
	struct mtk_raw_pipeline *pipe_chk;
	int raw_status = 0;
	int mask = 0x0;
	bool selected = false;
	int m;

	raw_status = mtk_raw_available_resource(pipe->raw);

	if (mtk_cam_is_stagger(ctx)) {
		selected = mtk_cam_raw_stagger_select(ctx, pipe, raw_status);
	} else if (pipe->feature_pending & MTK_CAM_FEATURE_TIMESHARE_MASK) {
		int ts_id, ts_id_chk;
		/*First, check if group ID used in every pipeline*/
		/*if yes , use same engine*/
		for (m = MTKCAM_SUBDEV_RAW_0; m < ARRAY_SIZE(pipe->raw->devs); m++) {
			pipe_chk = pipe->raw->pipelines + m;
			dev_info(cam->dev, "[%s] checking idx:%d pipe_id:%d pipe_chk_id:%d\n",
				__func__, m, pipe->id, pipe_chk->id);
			if (pipe->id != pipe_chk->id) {
				ts_id = pipe->feature_active &
						MTK_CAM_FEATURE_TIMESHARE_MASK;
				ts_id_chk = pipe_chk->feature_active &
							MTK_CAM_FEATURE_TIMESHARE_MASK;
				if (ts_id == ts_id_chk &&
					pipe_chk->enabled_raw != 0) {
					mask = pipe_chk->enabled_raw & MTKCAM_SUBDEV_RAW_MASK;
					pipe->enabled_raw |= mask;
					selected = true;
					break;
				}
			}
		}
		if (selected) {
			dev_info(cam->dev, "[%s] Timeshared (%d)- enabled_raw:0x%x as pipe:%d enabled_raw:0x%x\n",
				__func__, ts_id >> 8, pipe->enabled_raw,
				pipe_chk->id, pipe_chk->enabled_raw);
		} else {
			/*if no , use new engine from a->b->c*/
			for (m = MTKCAM_SUBDEV_RAW_0; m < ARRAY_SIZE(pipe->raw->devs); m++) {
				pipe_chk = pipe->raw->pipelines + m;
				mask = 1 << m;
				if (!(raw_status & mask)) {
					pipe->enabled_raw |= mask;
					selected = true;
					break;
				}
			}
		}
	} else if (pipe->res_config.raw_num_used == 3) {
		mask = 1 << MTKCAM_SUBDEV_RAW_0
			| 1 << MTKCAM_SUBDEV_RAW_1 | 1 << MTKCAM_SUBDEV_RAW_2;
		if (!(raw_status & mask)) {
			pipe->enabled_raw |= mask;
			selected = true;
		}
	} else if (pipe->res_config.raw_num_used == 2) {
		for (m = MTKCAM_SUBDEV_RAW_0; m >= MTKCAM_SUBDEV_RAW_0; m--) {
			mask = (1 << m) | (1 << (m + 1));
			if (!(raw_status & mask)) {
				pipe->enabled_raw |= mask;
				selected = true;
				break;
			}
		}
	} else {
		for (m = MTKCAM_SUBDEV_RAW_0; m < ARRAY_SIZE(pipe->raw->devs); m++) {
			mask = 1 << m;
			if (!(raw_status & mask)) {
				pipe->enabled_raw |= mask;
				selected = true;
				break;
			}
		}
	}
	mtk_raw_available_resource(pipe->raw);
	if (!selected)
		return -EINVAL;
	/**
	 * TODO: duplicated using raw case will implement in time sharing isp case
	 */

	return 0;
}

static int mtk_raw_sd_s_stream(struct v4l2_subdev *sd, int enable)
{
	struct mtk_raw_pipeline *pipe =
		container_of(sd, struct mtk_raw_pipeline, subdev);
	struct mtk_raw *raw = pipe->raw;
	struct mtk_cam_device *cam = dev_get_drvdata(raw->cam_dev);
	struct mtk_cam_ctx *ctx = mtk_cam_find_ctx(cam, &sd->entity);
	unsigned int i;

	if (WARN_ON(!ctx))
		return -EINVAL;

	if (enable) {
		/* K50: EXTERNAL-TABLE storage must exist before the first compose.
		 * The first CQ is made before stream_on(); allocating there would
		 * silently emit the inline table instead.  raw subdev s_stream is
		 * process context, so coherent DMA allocation is safe here.
		 */
		if (p_ext_table && !rubens_ext_tbl_va) {
			int ei;
			for (ei = 0; ei < ARRAY_SIZE(raw->devs) &&
			     !rubens_ext_tbl_va; ei++) {
				struct device *rdev = raw->devs[ei];

				if (!rdev || rubens_ext_tbl_init(dev_get_drvdata(rdev)))
					return -ENOMEM;
			}
		}
		pipe->feature_active = pipe->user_res.raw_res.feature;
		pipe->enabled_dmas = 0;
		ctx->pipe = pipe;
		ctx->used_raw_num++;
		/* K50: p_feature (when >= 0) forces the active feature set.  The
		 * vendor value can only arrive through the private raw_res
		 * control, which no mainline userspace here ever sets, so without
		 * this the OFFLINE_M2M path (0x100) is unreachable and the rawi
		 * output queue is silently ignored. */
		pipe->feature_active = (p_feature >= 0) ? p_feature :
				       pipe->user_res.raw_res.feature;
		/* K50: mtk_cam_is_m2m()/is_stagger_m2m() read feature_pending,
		 * which mtk_cam_raw_res_store() resets to raw_res.feature (0)
		 * on every S_FMT/selection, so keep it in sync here too. */
		if (p_feature >= 0)
			pipe->feature_pending = p_feature;

		ctx->pipe->hw_mode = pipe->res_config.hw_mode;
		ctx->pipe->hw_mode_pending = pipe->res_config.hw_mode;

		for (i = 0; i < ARRAY_SIZE(pipe->vdev_nodes); i++) {
			if (!pipe->vdev_nodes[i].enabled)
				continue;
			pipe->enabled_dmas |=
				(1ULL << pipe->vdev_nodes[i].desc.dma_port);
		}
	} else {
		for (i = 0; i < ARRAY_SIZE(raw->devs); i++) {
			if (pipe->enabled_raw & 1 << i) {
				dev_info(raw->cam_dev, "%s: power off raw (%d)\n", __func__, i);
				pm_runtime_put_sync(raw->devs[i]);
			}
		}
	}

	dev_info(raw->cam_dev, "%s:raw-%d: en %d, dev 0x%x dmas 0x%x hw_mode %d\n",
		 __func__, pipe->id, enable, pipe->enabled_raw,
		 pipe->enabled_dmas, ctx->pipe->hw_mode);

	return 0;
}



static bool mtk_raw_try_fmt(struct v4l2_subdev *sd,
			    struct v4l2_subdev_format *fmt)
{
	struct mtk_raw_pipeline *pipe =
		container_of(sd, struct mtk_raw_pipeline, subdev);
	struct mtk_raw *raw = pipe->raw;
	unsigned int user_fmt;

	dev_dbg(raw->cam_dev, "%s:s_fmt: check format 0x%x, w:%d, h:%d field:%d\n",
		sd->name, fmt->format.code, fmt->format.width,
		fmt->format.height, fmt->format.field);

	/* check sensor format */
	if (fmt->pad == MTK_RAW_SINK) {
		user_fmt = mtk_cam_get_sensor_fmt(fmt->format.code);
		if (user_fmt == MTKCAM_IPI_IMG_FMT_UNKNOWN)
			return false;
	}

	return true;
}

struct v4l2_mbus_framefmt*
mtk_raw_pipeline_get_fmt(struct mtk_raw_pipeline *pipe,
			 struct v4l2_subdev_state *cfg,
			 int padid, int which)
{
	/* format invalid and return default format */
	if (which == V4L2_SUBDEV_FORMAT_TRY)
		return v4l2_subdev_state_get_format(cfg, padid);

	if (WARN_ON(padid >= pipe->subdev.entity.num_pads))
		return &pipe->cfg[0].mbus_fmt;

	return &pipe->cfg[padid].mbus_fmt;
}

struct v4l2_rect*
mtk_raw_pipeline_get_selection(struct mtk_raw_pipeline *pipe,
			       struct v4l2_subdev_state *cfg,
			       int pad, int which)
{
	/* format invalid and return default format */
	if (which == V4L2_SUBDEV_FORMAT_TRY)
		return v4l2_subdev_state_get_crop(cfg, pad);

	if (WARN_ON(pad >= pipe->subdev.entity.num_pads))
		return &pipe->cfg[0].crop;

	return &pipe->cfg[pad].crop;
}

static void propagate_fmt(struct v4l2_mbus_framefmt *sink_mf,
			  struct v4l2_mbus_framefmt *source_mf, int w, int h)
{
	source_mf->code = sink_mf->code;
	source_mf->colorspace = sink_mf->colorspace;
	source_mf->field = sink_mf->field;
	source_mf->width = w;
	source_mf->height = h;
}

bool mtk_raw_fmt_get_res(struct v4l2_subdev *sd,
					  struct v4l2_subdev_format *fmt,
					  struct mtk_cam_resource *res)
{
	void *user_ptr;
	u64 addr;

	addr = ((u64)fmt->reserved[1] << 32) | fmt->reserved[2];
	user_ptr = (void *)addr;
	if (!user_ptr) {
		dev_info(sd->v4l2_dev->dev, "%s: mtk_cam_resource is null\n",
			__func__);
		return false;
	}

	if (copy_from_user(res, user_ptr, sizeof(*res))) {
		dev_info(sd->v4l2_dev->dev, "%s: copy_from_user failedm user_ptr:%p\n",
			__func__, user_ptr);
		return false;
	}

	dev_dbg(sd->v4l2_dev->dev, "%s:sensor:%d/%d/%lld/%d/%d, raw:%d/%d/%d/%d/%d/%d/%d/%d/%lld/%d\n",
		__func__,
		res->sensor_res.hblank, res->sensor_res.vblank,
		res->sensor_res.pixel_rate,	res->sensor_res.interval.denominator,
		res->sensor_res.interval.numerator,
		res->raw_res.feature, res->raw_res.bin, res->raw_res.path_sel,
		res->raw_res.raw_max, res->raw_res.raw_min, res->raw_res.raw_used,
		res->raw_res.strategy, res->raw_res.pixel_mode,
		res->raw_res.throughput, res->raw_res.hw_mode);

	return res;
}

bool mtk_raw_sel_get_res(struct v4l2_subdev *sd,
					  struct v4l2_subdev_selection *sel,
					  struct mtk_cam_resource *res)
{
	void *user_ptr;
	u64 addr;

	addr = ((u64)sel->reserved[1] << 32) | sel->reserved[2];
	user_ptr = (void *)addr;
	if (!user_ptr) {
		dev_info(sd->v4l2_dev->dev, "%s: mtk_cam_resource is null\n",
			__func__);
		return false;
	}

	if (copy_from_user(res, user_ptr, sizeof(*res))) {
		dev_info(sd->v4l2_dev->dev, "%s: copy_from_user failedm user_ptr:%p\n",
			__func__, user_ptr);
		return false;
	}

	return res;
}

int mtk_raw_set_src_pad_selection_default(struct v4l2_subdev *sd,
					  struct v4l2_subdev_state *cfg,
					  struct v4l2_mbus_framefmt *sink_fmt,
					  struct mtk_cam_resource *res,
					  int pad, int which)
{
	struct v4l2_rect *source_sel;
	struct mtk_raw_pipeline *pipe;

	pipe = container_of(sd, struct mtk_raw_pipeline, subdev);
	source_sel = mtk_raw_pipeline_get_selection(pipe, cfg, pad, which);
	if (source_sel->width > sink_fmt->width) {
		source_sel->width = sink_fmt->width;
		/* may need some log */
	}

	if (source_sel->height > sink_fmt->height) {
		source_sel->height = sink_fmt->height;
		/* may need some log */
	}

	return 0;

}

int mtk_raw_set_src_pad_selection_yuv(struct v4l2_subdev *sd,
					  struct v4l2_subdev_state *cfg,
					  struct v4l2_mbus_framefmt *sink_fmt,
					  struct mtk_cam_resource *res,
					  int pad, int which)
{
	int i;
	struct v4l2_rect *prev_yuv = NULL, *source_sel, *tmp_sel;
	struct v4l2_mbus_framefmt *framefmt;
	struct mtk_raw_pipeline *pipe;

	pipe = container_of(sd, struct mtk_raw_pipeline, subdev);
	mtk_raw_set_src_pad_selection_default(sd, cfg, sink_fmt, res, pad, which);
	source_sel = mtk_raw_pipeline_get_selection(pipe, cfg, pad, which);

	for (i = MTK_RAW_YUVO_1_OUT; i < pad; i++) {
		framefmt = mtk_raw_pipeline_get_fmt(pipe, cfg, pad, which);
		tmp_sel = mtk_raw_pipeline_get_selection(pipe, cfg, pad, which);

		/* Skip disabled YUV pad */
		if (!mtk_cam_is_pad_fmt_enable(framefmt))
			continue;

		prev_yuv = tmp_sel;
	}

	if (prev_yuv) {
		if (source_sel->width != prev_yuv->width) {
			source_sel->width = prev_yuv->width;
			/* may need some log */
		}

		if (source_sel->height != prev_yuv->height) {
			source_sel->height = prev_yuv->height;
			/* may need some log */
		}
	}

	return 0;

}

struct v4l2_mbus_framefmt*
mtk_raw_get_sink_pad_framefmt(struct v4l2_subdev *sd,
					  struct v4l2_subdev_state *cfg, int which)
{
	struct v4l2_mbus_framefmt *sink_fmt = NULL, *tmp_fmt;
	struct mtk_raw_pipeline *pipe;
	int i;

	pipe = container_of(sd, struct mtk_raw_pipeline, subdev);
	for (i = MTK_RAW_SINK; i < MTK_RAW_SOURCE_BEGIN; i++) {
		tmp_fmt = mtk_raw_pipeline_get_fmt(pipe, cfg, i, which);
		if (i != MTK_RAW_META_IN &&
			mtk_cam_is_pad_fmt_enable(tmp_fmt)) {
			sink_fmt = tmp_fmt;
			break;
		}
	}

	return sink_fmt;
}

static int mtk_raw_set_pad_selection(struct v4l2_subdev *sd,
					  struct v4l2_subdev_state *cfg,
					  struct v4l2_subdev_selection *sel)
{
	struct v4l2_mbus_framefmt *sink_fmt = NULL;
	struct mtk_raw_pipeline *pipe;
	struct mtk_cam_video_device *node;
	struct mtk_cam_resource *res = NULL;
	struct v4l2_rect *crop;
	int ret;

	if (sel->pad < MTK_RAW_MAIN_STREAM_OUT || sel->pad >= MTK_RAW_META_OUT_BEGIN)
		return -EINVAL;

	pipe = container_of(sd, struct mtk_raw_pipeline, subdev);

	/*
	 * Find the sink pad fmt, there must be one eanbled sink pad at least
	 */
	sink_fmt = mtk_raw_get_sink_pad_framefmt(sd, cfg, sel->which);
	if (!sink_fmt)
		return -EINVAL;

	node = &pipe->vdev_nodes[sel->pad - MTK_RAW_SINK_NUM];
	crop = mtk_raw_pipeline_get_selection(pipe, cfg, sel->pad, sel->which);
	*crop = sel->r;
	ret = node->desc.pad_ops->set_pad_selection(sd, cfg, sink_fmt, res, sel->pad, sel->which);
	if (ret)
		return -EINVAL;

	sel->r = *crop;

	return 0;
}

static int mtk_raw_get_pad_selection(struct v4l2_subdev *sd,
					  struct v4l2_subdev_state *cfg,
					  struct v4l2_subdev_selection *sel)
{
	return 0;
}

int mtk_raw_set_sink_pad_fmt(struct v4l2_subdev *sd,
			   struct v4l2_subdev_state *cfg,
			   struct v4l2_subdev_format *fmt)
{
	struct device *dev;
	struct mtk_cam_video_device *node;
	const char *node_str;
	const struct mtk_cam_format_desc *fmt_desc;
	struct mtk_raw_pipeline *pipe;
	int i;
	int ipi_fmt;
	struct v4l2_mbus_framefmt *framefmt, *source_fmt = NULL, *tmp_fmt;

	/* Do nothing for pad to meta video device */
	if (fmt->pad == MTK_RAW_META_IN)
		return 0;

	dev = sd->v4l2_dev->dev;
	pipe = container_of(sd, struct mtk_raw_pipeline, subdev);
	framefmt = mtk_raw_pipeline_get_fmt(pipe, cfg, fmt->pad, fmt->which);

	/* If data from sensor, we check the size with max imgo size*/
	if (fmt->pad < MTK_RAW_SINK_NUM) {
		/* from sensor */
		node = &pipe->vdev_nodes[MTK_RAW_MAIN_STREAM_OUT - MTK_RAW_SINK_NUM];
		node_str = "sink";
	} else {
		/* from memory */
		node = &pipe->vdev_nodes[fmt->pad - MTK_RAW_SINK_NUM];
		node_str = node->desc.name;
	}

	ipi_fmt = mtk_cam_get_sensor_fmt(framefmt->code);
	if (ipi_fmt == MTKCAM_IPI_IMG_FMT_UNKNOWN) {
		/**
		 * Set imgo's default fmt, the user must check
		 * if the pad sink format is the same as the
		 * source format of the link before stream on.
		 */
		fmt_desc = &node->desc.fmts[node->desc.default_fmt_idx];
		framefmt->code = fmt_desc->pfmt.code;
		dev_info(dev,
			"%s(%d): Adjust unaccept fmt code on sink pad:%d, 0x%x->0x%x\n",
			__func__, fmt->which, fmt->pad, fmt->format.code, framefmt->code);
	}

	/* Reset pads' enable state*/
	for (i = MTK_RAW_SINK; i < MTK_RAW_META_OUT_BEGIN; i++) {
		if (i == MTK_RAW_META_IN)
			continue;

		tmp_fmt = mtk_raw_pipeline_get_fmt(pipe, cfg, i, fmt->which);
		mtk_cam_pad_fmt_enable(tmp_fmt, false);
	}

	/* TODO: copy the filed we are used only*/
	*framefmt = fmt->format;
	if (framefmt->width > node->desc.frmsizes->stepwise.max_width)
		framefmt->width = node->desc.frmsizes->stepwise.max_width;

	if (framefmt->height > node->desc.frmsizes->stepwise.max_height)
		framefmt->height = node->desc.frmsizes->stepwise.max_height;

	mtk_cam_pad_fmt_enable(framefmt, true);

	dev_info(dev,
		"%s(%d): Set fmt pad:%d(%s), code/w/h = 0x%x/%d/%d\n",
		__func__, fmt->which, fmt->pad, node_str,
		framefmt->code, framefmt->width, framefmt->height);

	/* Propagation inside subdev */
	for (i = MTK_RAW_SOURCE_BEGIN; i < MTK_RAW_META_OUT_BEGIN; i++) {
		source_fmt = mtk_raw_pipeline_get_fmt(pipe, cfg, i, fmt->which);

		/* Get default format's desc for the pad */
		node = &pipe->vdev_nodes[i - MTK_RAW_SINK_NUM];

		/**
		 * Propagate the size from sink pad to source pades, adjusted
		 * based on each pad's default format.
		 */
		if (source_fmt->width > node->desc.frmsizes->stepwise.max_width)
			source_fmt->width = node->desc.frmsizes->stepwise.max_width;
		else
			source_fmt->width = framefmt->width;

		if (source_fmt->height > node->desc.frmsizes->stepwise.max_height)
			source_fmt->height = node->desc.frmsizes->stepwise.max_height;
		else
			source_fmt->height = framefmt->height;

		dev_dbg(dev,
			"%s(%d): Propagate to pad:%d(%s), (0x%x/%d/%d)\n",
			__func__, fmt->which, fmt->pad, node->desc.name,
			source_fmt->code, source_fmt->width, source_fmt->height);

	}

	return 0;
}

int mtk_raw_set_src_pad_fmt_default(struct v4l2_subdev *sd,
			   struct v4l2_subdev_state *cfg,
			   struct v4l2_mbus_framefmt *sink_fmt,
			   struct mtk_cam_resource *res,
			   int pad, int which)
{
	struct device *dev;
	struct v4l2_mbus_framefmt *source_fmt;
	struct mtk_raw_pipeline *pipe =
		container_of(sd, struct mtk_raw_pipeline, subdev);
	struct mtk_cam_video_device *node;

	dev = sd->v4l2_dev->dev;
	node = &pipe->vdev_nodes[pad - MTK_RAW_SINK_NUM];
	source_fmt = mtk_raw_pipeline_get_fmt(pipe, cfg, pad, which);
	if (source_fmt->width > sink_fmt->width) {
		dev_info(dev,
			"%s(%d): adjusted: width(%d) over sink (%d)\n",
			__func__, which, pad, node->desc.name,
			source_fmt->width, sink_fmt->width);
		source_fmt->width = sink_fmt->width;

	}

	if (source_fmt->height > sink_fmt->height) {
		dev_info(dev,
			"%s(%d): adjusted: width(%d) over sink (%d)\n",
			__func__, which, pad, node->desc.name,
			source_fmt->height, sink_fmt->height);
		source_fmt->height = sink_fmt->height;
	}

	if (source_fmt->width > node->desc.frmsizes->stepwise.max_width) {
		dev_info(dev,
			"%s(%d): adjusted: width(%d) over max (%d)\n",
			__func__, which, pad, node->desc.name,
			source_fmt->width, node->desc.frmsizes->stepwise.max_width);
		source_fmt->width = node->desc.frmsizes->stepwise.max_width;
	}

	if (source_fmt->height > node->desc.frmsizes->stepwise.max_height) {
		dev_info(dev,
			"%s(%d): adjusted: height(%d) over max (%d)\n",
			__func__, which, pad, node->desc.name,
			source_fmt->height, node->desc.frmsizes->stepwise.max_height);
	}

	return 0;

}

int mtk_raw_set_src_pad_fmt_rzh1n2(struct v4l2_subdev *sd,
			   struct v4l2_subdev_state *cfg,
			   struct v4l2_mbus_framefmt *sink_fmt,
			   struct mtk_cam_resource *res,
			   int pad, int which)
{
	struct device *dev;
	struct v4l2_mbus_framefmt *source_fmt;
	struct v4l2_mbus_framefmt *tmp_fmt;
	struct mtk_cam_video_device *node;
	struct mtk_raw_pipeline *pipe =
		container_of(sd, struct mtk_raw_pipeline, subdev);

	dev = sd->v4l2_dev->dev;
	mtk_raw_set_src_pad_fmt_default(sd, cfg, sink_fmt, res, pad, which);
	source_fmt = mtk_raw_pipeline_get_fmt(pipe, cfg, pad, which);
	node = &pipe->vdev_nodes[pad - MTK_RAW_SINK_NUM];

	/* rzh1n2to_r1 and rzh1n2to_r3 size must be the same */
	if (pad == MTK_RAW_RZH1N2TO_3_OUT) {
		tmp_fmt = mtk_raw_pipeline_get_fmt(pipe, cfg, MTK_RAW_RZH1N2TO_1_OUT, which);
		if (mtk_cam_is_pad_fmt_enable(tmp_fmt) &&
			source_fmt->height != tmp_fmt->height &&
			source_fmt->width != tmp_fmt->width) {
			dev_info(dev,
				"%s(%d): adjusted: rzh1n2to_r3(%d,%d) and rzh1n2to_r1(%d,%d) must have the same sz\n",
				__func__, which, pad, node->desc.name,
				source_fmt->width, source_fmt->height,
				tmp_fmt->width, tmp_fmt->height);
			source_fmt->width = tmp_fmt->width;
			source_fmt->height = tmp_fmt->height;
		}

	}

	return 0;

}

int mtk_raw_set_src_pad_fmt(struct v4l2_subdev *sd,
			   struct v4l2_subdev_state *cfg,
			   struct v4l2_subdev_format *fmt)
{
	struct device *dev;
	struct mtk_cam_resource res;
	struct mtk_cam_video_device *node;
	const struct mtk_cam_format_desc *fmt_desc;
	struct mtk_raw_pipeline *pipe;
	int ret = 0;
	struct v4l2_mbus_framefmt *source_fmt, *sink_fmt = NULL;

	/* Do nothing for pad to meta video device */
	if (fmt->pad >= MTK_RAW_META_OUT_BEGIN)
		return 0;

	pipe = container_of(sd, struct mtk_raw_pipeline, subdev);
	dev = sd->v4l2_dev->dev;
	node = &pipe->vdev_nodes[fmt->pad - MTK_RAW_SINK_NUM];

	/*
	 * Find the sink pad fmt, there must be one eanbled sink pad at least
	 */
	sink_fmt = mtk_raw_get_sink_pad_framefmt(sd, cfg, fmt->which);
	if (!sink_fmt) {
		dev_info(dev,
			"%s(%d): Set fmt pad:%d(%s), no s_fmt on sink pad\n",
			__func__, fmt->which, fmt->pad, node->desc.name);
		return -EINVAL;
	}

	fmt_desc = &node->desc.fmts[node->desc.default_fmt_idx];
	/*
	 * RUBENS mainline: the Android HAL passes the resource configuration
	 * through V4L2_CID_MTK_CAM_RAW_RESOURCE_CALC (cached in
	 * pipe->user_res), not through a user pointer smuggled into
	 * v4l2_subdev_format.reserved[]. Upstream isp7x dropped this lookup
	 * entirely. Accept the legacy pointer when a caller still provides
	 * one, otherwise fall back to the cached resource instead of failing:
	 * failing here aborts S_FMT on every output pad the HAL configures
	 * (main-stream/yuvo/rzh1n2to), which leaves those DMA outputs
	 * unprogrammed and the request never completes.
	 */
	if (!mtk_raw_fmt_get_res(sd, fmt, &res))
		res = pipe->user_res;

	pr_info("RUBENS-SFMT pad=%d(%s) which=%d w=%u h=%u code=0x%x\n",
		fmt->pad, node->desc.name, fmt->which,
		fmt->format.width, fmt->format.height, fmt->format.code);

	if (node->desc.pad_ops->set_pad_fmt) {
		/* call source pad's set_pad_fmt op to adjust fmt by pad */
		source_fmt = mtk_raw_pipeline_get_fmt(pipe, cfg, fmt->pad, fmt->which);
		/* TODO: copy the fileds we are used only*/
		*source_fmt = fmt->format;
		ret = node->desc.pad_ops->set_pad_fmt(sd, cfg, sink_fmt, &res, fmt->pad,
											fmt->which);
	}

	if (ret)
		return ret;

	dev_dbg(dev,
		"%s(%d): s_fmt to pad:%d(%s), user(0x%x/%d/%d) driver(0x%x/%d/%d)\n",
		__func__, fmt->which, fmt->pad, node->desc.name,
		fmt->format.code, fmt->format.width, fmt->format.height,
		source_fmt->code, source_fmt->width, source_fmt->height);
	mtk_cam_pad_fmt_enable(source_fmt, false);
	fmt->format = *source_fmt;

	return 0;
}

int mtk_raw_try_pad_fmt(struct v4l2_subdev *sd,
				struct v4l2_subdev_state *cfg,
				struct v4l2_subdev_format *fmt)
{

	if (fmt->pad >= MTK_RAW_SINK && fmt->pad < MTK_RAW_SOURCE_BEGIN)
		mtk_raw_set_sink_pad_fmt(sd, cfg, fmt);
	else if (fmt->pad < MTK_RAW_PIPELINE_PADS_NUM)
		mtk_raw_set_src_pad_fmt(sd, cfg, fmt);
	else
		return -EINVAL;

	return 0;
}

unsigned int mtk_cam_get_rawi_sensor_pixel_fmt(unsigned int fmt)
{
	// return V4L2_PIX_FMT_MTISP for matching
	// length returned by mtk_cam_get_pixel_bits()
	// with ipi_fmt returned by mtk_cam_get_sensor_fmt()

	switch (fmt & SENSOR_FMT_MASK) {
	case MEDIA_BUS_FMT_SBGGR8_1X8:
		return V4L2_PIX_FMT_SBGGR8;
	case MEDIA_BUS_FMT_SGBRG8_1X8:
		return V4L2_PIX_FMT_SGBRG8;
	case MEDIA_BUS_FMT_SGRBG8_1X8:
		return V4L2_PIX_FMT_SGRBG8;
	case MEDIA_BUS_FMT_SRGGB8_1X8:
		return V4L2_PIX_FMT_SRGGB8;
	case MEDIA_BUS_FMT_SBGGR10_1X10:
		return V4L2_PIX_FMT_MTISP_SBGGR10;
	case MEDIA_BUS_FMT_SGBRG10_1X10:
		return V4L2_PIX_FMT_MTISP_SGBRG10;
	case MEDIA_BUS_FMT_SGRBG10_1X10:
		return V4L2_PIX_FMT_MTISP_SGRBG10;
	case MEDIA_BUS_FMT_SRGGB10_1X10:
		return V4L2_PIX_FMT_MTISP_SGRBG10;
	case MEDIA_BUS_FMT_SBGGR12_1X12:
		return V4L2_PIX_FMT_MTISP_SBGGR12;
	case MEDIA_BUS_FMT_SGBRG12_1X12:
		return V4L2_PIX_FMT_MTISP_SGBRG12;
	case MEDIA_BUS_FMT_SGRBG12_1X12:
		return V4L2_PIX_FMT_MTISP_SGRBG12;
	case MEDIA_BUS_FMT_SRGGB12_1X12:
		return V4L2_PIX_FMT_MTISP_SRGGB12;
	case MEDIA_BUS_FMT_SBGGR14_1X14:
		return V4L2_PIX_FMT_MTISP_SBGGR14;
	case MEDIA_BUS_FMT_SGBRG14_1X14:
		return V4L2_PIX_FMT_MTISP_SGBRG14;
	case MEDIA_BUS_FMT_SGRBG14_1X14:
		return V4L2_PIX_FMT_MTISP_SGRBG14;
	case MEDIA_BUS_FMT_SRGGB14_1X14:
		return V4L2_PIX_FMT_MTISP_SRGGB14;
	default:
		break;
	}
	return V4L2_PIX_FMT_MTISP_SBGGR14;
}

static int mtk_raw_call_set_fmt(struct v4l2_subdev *sd,
				struct v4l2_subdev_state *cfg,
				struct v4l2_subdev_format *fmt,
				bool streaming)
{
	struct mtk_raw_pipeline *pipe =
		container_of(sd, struct mtk_raw_pipeline, subdev);
	struct mtk_raw *raw = pipe->raw;
	struct v4l2_mbus_framefmt *mf;
	unsigned int sink_ipi_fmt = MTKCAM_IPI_IMG_FMT_UNKNOWN;

	if (!sd || !fmt) {
		dev_dbg(raw->cam_dev, "%s: Required sd(%p), fmt(%p)\n",
			__func__, sd, fmt);
		return -EINVAL;
	}

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY && !cfg) {
		dev_dbg(raw->cam_dev, "%s: Required sd(%p), cfg(%p) for FORMAT_TRY\n",
					__func__, sd, cfg);
		return -EINVAL;
	}


	if (!mtk_raw_try_fmt(sd, fmt) &&
		!mtk_cam_feature_is_pure_m2m(
			pipe->feature_pending)) {
		mf = mtk_raw_pipeline_get_fmt(pipe, cfg, fmt->pad, fmt->which);
		fmt->format = *mf;
		dev_info(raw->cam_dev,
			 "sd:%s pad:%d didn't apply and keep format w/h/code %d/%d/0x%x\n",
			 sd->name, fmt->pad, mf->width, mf->height, mf->code);
	} else {
		mf = mtk_raw_pipeline_get_fmt(pipe, cfg, fmt->pad, fmt->which);
		*mf = fmt->format;
		dev_dbg(raw->cam_dev,
			"sd:%s pad:%d set format w/h/code %d/%d/0x%x\n",
			sd->name, fmt->pad, mf->width, mf->height, mf->code);
	}

	/* sink pad format propagate to source pad */
	if (fmt->pad == MTK_RAW_SINK) {
		struct v4l2_mbus_framefmt *source_mf;
		struct v4l2_format *img_fmt;

		if (fmt->which == V4L2_SUBDEV_FORMAT_ACTIVE) {
			img_fmt = &pipe->vdev_nodes[MTK_RAW_SINK].sink_fmt_for_dc_rawi;
			img_fmt->fmt.pix_mp.width = mf->width;
			img_fmt->fmt.pix_mp.height = mf->height;

			sink_ipi_fmt = mtk_cam_get_sensor_fmt(mf->code);

			if (sink_ipi_fmt == MTKCAM_IPI_IMG_FMT_UNKNOWN) {
				dev_info(raw->cam_dev,
					"%s: sink_ipi_fmt not found\n");

				sink_ipi_fmt = MTKCAM_IPI_IMG_FMT_BAYER14;
			}

			img_fmt->fmt.pix_mp.pixelformat =
				mtk_cam_get_rawi_sensor_pixel_fmt(mf->code);

			img_fmt->fmt.pix_mp.plane_fmt[0].bytesperline =
				mtk_cam_dmao_xsize(mf->width, sink_ipi_fmt, 3);
			img_fmt->fmt.pix_mp.plane_fmt[0].sizeimage =
				img_fmt->fmt.pix_mp.plane_fmt[0].bytesperline *
				img_fmt->fmt.pix_mp.height;

			img_fmt = &pipe->vdev_nodes[MTK_RAW_SINK].pending_fmt;

			img_fmt->fmt.pix_mp.width = mf->width;
			img_fmt->fmt.pix_mp.height = mf->height;

			dev_dbg(raw->cam_dev,
				"%s: sd:%s update sink pad format %dx%d code 0x%x\n",
				__func__, sd->name,
				img_fmt->fmt.pix_mp.width,
				img_fmt->fmt.pix_mp.height,
				mf->code);
		}

		source_mf = mtk_raw_pipeline_get_fmt(pipe, cfg,
						     MTK_RAW_MAIN_STREAM_OUT,
						     fmt->which);

		if (streaming) {
			propagate_fmt(mf, source_mf, mf->width, mf->height);

			return 0;
		}

		/**
		 * User will trigger resource calc with V4L2_CID_MTK_CAM_RAW_RESOURCE_CALC
		 * so we don't need to trigger it here anymore.
		 */
		propagate_fmt(mf, source_mf, mf->width, mf->height);
	}

	return 0;
}

int mtk_raw_call_pending_set_fmt(struct v4l2_subdev *sd,
				 struct v4l2_subdev_format *fmt)
{
	struct mtk_raw_pipeline *pipe =
		container_of(sd, struct mtk_raw_pipeline, subdev);
	struct mtk_cam_device *cam = dev_get_drvdata(pipe->raw->cam_dev);

	/* We only allow V4L2_SUBDEV_FORMAT_ACTIVE for pending set fmt */
	if (fmt->which != V4L2_SUBDEV_FORMAT_ACTIVE) {
		dev_info(cam->dev,
			"%s:pipe(%d):pad(%d): only allow V4L2_SUBDEV_FORMAT_ACTIVE\n",
			__func__, pipe->id, fmt->pad);
		return -EINVAL;
	}

	return mtk_raw_call_set_fmt(sd, NULL, fmt, true);
}

static int mtk_raw_set_fmt(struct v4l2_subdev *sd,
			   struct v4l2_subdev_state *cfg,
			   struct v4l2_subdev_format *fmt)
{
	struct media_request *req;
	struct mtk_cam_request *cam_req;
	struct mtk_cam_request_stream_data *stream_data;

	struct mtk_raw_pipeline *pipe =
		container_of(sd, struct mtk_raw_pipeline, subdev);
	struct mtk_cam_device *cam = dev_get_drvdata(pipe->raw->cam_dev);

	if (fmt->which == V4L2_SUBDEV_FORMAT_TRY)
		return mtk_raw_try_pad_fmt(sd, cfg, fmt);

	/* if the pipeline is streaming, pending the change */
	if (!media_entity_is_streaming(&sd->entity))
		return mtk_raw_call_set_fmt(sd, cfg, fmt, false);

	if (v4l2_subdev_format_request_fd(fmt) <= 0)
		return -EINVAL;

	req = media_request_get_by_fd(&cam->media_dev,
				v4l2_subdev_format_request_fd(fmt));
	if (req) {
		cam_req = to_mtk_cam_req(req);
		dev_info(cam->dev, "sd:%s pad:%d pending success, req fd(%d)\n",
			sd->name, fmt->pad, v4l2_subdev_format_request_fd(fmt));
	} else {
		dev_info(cam->dev, "sd:%s pad:%d pending failed, req fd(%d) invalid\n",
			sd->name, fmt->pad, v4l2_subdev_format_request_fd(fmt));
		return -EINVAL;
	}

	stream_data = mtk_cam_req_get_s_data_no_chk(cam_req, pipe->id, 0);
	stream_data->pad_fmt_update |= (1 << fmt->pad);
	stream_data->pad_fmt[fmt->pad] = *fmt;

	media_request_put(req);

	return 0;
}

static int mtk_raw_get_fmt(struct v4l2_subdev *sd,
			   struct v4l2_subdev_state *cfg,
			  struct v4l2_subdev_format *fmt)
{
	struct mtk_raw_pipeline *pipe =
		container_of(sd, struct mtk_raw_pipeline, subdev);
	struct mtk_raw *raw = pipe->raw;
	struct v4l2_mbus_framefmt *mf;

	mf = mtk_raw_pipeline_get_fmt(pipe, cfg, fmt->pad, fmt->which);
	fmt->format = *mf;
	dev_dbg(raw->cam_dev, "sd:%s pad:%d get format w/h/code %d/%d/0x%x\n",
		sd->name, fmt->pad, fmt->format.width, fmt->format.height,
		fmt->format.code);

	return 0;
}

void mtk_cam_update_sensor(struct mtk_cam_ctx *ctx, struct v4l2_subdev *sensor)
{
	ctx->prev_sensor = ctx->sensor;
	ctx->sensor = sensor;
}

struct v4l2_subdev *mtk_cam_find_sensor(struct mtk_cam_ctx *ctx,
					struct media_entity *entity)
{
	struct media_graph graph;
	struct v4l2_subdev *sensor = NULL;
	int ret;

	ret = media_graph_walk_init(&graph, &ctx->cam->media_dev);
	if (ret)
		return NULL;

	media_graph_walk_start(&graph, entity);

	while ((entity = media_graph_walk_next(&graph))) {
		dev_dbg(ctx->cam->dev, "linked entity: %s\n", entity->name);
		sensor = NULL;

		switch (entity->function) {
		case MEDIA_ENT_F_CAM_SENSOR:
			sensor = media_entity_to_v4l2_subdev(entity);
			break;
		default:
			break;
		}

		if (sensor)
			break;
	}

	media_graph_walk_cleanup(&graph);

	return sensor;
}

unsigned int mtk_raw_get_hdr_scen_id(
	struct mtk_cam_ctx *ctx)
{
	unsigned int hw_scen =
		(1 << MTKCAM_IPI_HW_PATH_ON_THE_FLY_DCIF_STAGGER);

	if (mtk_cam_hw_is_otf(ctx))
		hw_scen = (1 << MTKCAM_IPI_HW_PATH_ON_THE_FLY_DCIF_STAGGER);
	else if (mtk_cam_hw_is_dc(ctx))
		hw_scen = (1 << MTKCAM_IPI_HW_PATH_OFFLINE_SRT_DCIF_STAGGER);
	else if (mtk_cam_hw_is_offline(ctx))
		hw_scen = (1 << MTKCAM_IPI_HW_PATH_OFFLINE_STAGGER);

	return hw_scen;
}

static int mtk_cam_media_link_setup(struct media_entity *entity,
				    const struct media_pad *local,
				    const struct media_pad *remote, u32 flags)
{
	struct mtk_raw_pipeline *pipe =
		container_of(entity, struct mtk_raw_pipeline, subdev.entity);
	struct mtk_raw *raw = pipe->raw;
	u32 pad = local->index;

	dev_dbg(raw->cam_dev, "%s: raw %d: remote:%s:%d->local:%s:%d flags:0x%x\n",
		__func__, pipe->id, remote->entity->name, remote->index,
		local->entity->name, local->index, flags);

	if (pad < MTK_RAW_PIPELINE_PADS_NUM && pad != MTK_RAW_SINK)
		pipe->vdev_nodes[pad - MTK_RAW_SINK_NUM].enabled =
			!!(flags & MEDIA_LNK_FL_ENABLED);

	if (!media_entity_is_streaming(entity) && !(flags & MEDIA_LNK_FL_ENABLED))
		memset(pipe->cfg, 0, sizeof(pipe->cfg));

	if (pad == MTK_RAW_SINK && flags & MEDIA_LNK_FL_ENABLED)
		pipe->res_config.seninf =
			media_entity_to_v4l2_subdev(remote->entity);

	return 0;
}

struct mtk_raw_pipeline*
mtk_cam_get_link_enabled_raw(struct v4l2_subdev *seninf)
{
	struct mtk_cam_device *cam;
	int i;

	cam = container_of(seninf->v4l2_dev->mdev, struct mtk_cam_device, media_dev);
	for (i = MTKCAM_SUBDEV_RAW_0; i <= MTKCAM_SUBDEV_RAW_END; i++) {
		if (cam->raw.pipelines[i].res_config.seninf == seninf)
			return &cam->raw.pipelines[i];
	}

	return NULL;
}



static const struct v4l2_subdev_core_ops mtk_raw_subdev_core_ops = {
	.subscribe_event = mtk_raw_sd_subscribe_event,
	.unsubscribe_event = v4l2_event_subdev_unsubscribe,
};

static const struct v4l2_subdev_video_ops mtk_raw_subdev_video_ops = {
	.s_stream =  mtk_raw_sd_s_stream,
};

static const struct v4l2_subdev_pad_ops mtk_raw_subdev_pad_ops = {
	.link_validate = mtk_cam_link_validate,
		.set_fmt = mtk_raw_set_fmt,
	.get_fmt = mtk_raw_get_fmt,
	.set_selection = mtk_raw_set_pad_selection,
	.get_selection = mtk_raw_get_pad_selection,
};

static const struct v4l2_subdev_ops mtk_raw_subdev_ops = {
	.core = &mtk_raw_subdev_core_ops,
	.video = &mtk_raw_subdev_video_ops,
	.pad = &mtk_raw_subdev_pad_ops,
};

static const struct media_entity_operations mtk_cam_media_entity_ops = {
	.link_setup = mtk_cam_media_link_setup,
	.link_validate = v4l2_subdev_link_validate,
};

static const struct v4l2_ioctl_ops mtk_cam_v4l2_vout_ioctl_ops = {
	.vidioc_querycap = mtk_cam_vidioc_querycap,
	.vidioc_enum_framesizes = mtk_cam_vidioc_enum_framesizes,
	.vidioc_enum_fmt_vid_out = mtk_cam_vidioc_enum_fmt,
	.vidioc_g_fmt_vid_out_mplane = mtk_cam_vidioc_g_fmt,
	.vidioc_s_fmt_vid_out_mplane = mtk_cam_vidioc_s_fmt,
	.vidioc_try_fmt_vid_out_mplane = mtk_cam_vidioc_try_fmt,
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
	.vidioc_subscribe_event = v4l2_ctrl_subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,
};

static const struct v4l2_ioctl_ops mtk_cam_v4l2_vcap_ioctl_ops = {
	.vidioc_querycap = mtk_cam_vidioc_querycap,
	.vidioc_enum_input = mtk_cam_vidioc_enum_input,
	.vidioc_g_input = mtk_cam_vidioc_g_input,
	.vidioc_s_input = mtk_cam_vidioc_s_input,
	.vidioc_g_parm = mtk_cam_vidioc_g_parm,
	.vidioc_s_parm = mtk_cam_vidioc_s_parm,
	.vidioc_enum_framesizes = mtk_cam_vidioc_enum_framesizes,
	.vidioc_enum_fmt_vid_cap = mtk_cam_vidioc_enum_fmt,
	.vidioc_g_fmt_vid_cap_mplane = mtk_cam_vidioc_g_fmt,
	.vidioc_s_fmt_vid_cap_mplane = mtk_cam_vidioc_s_fmt,
	.vidioc_try_fmt_vid_cap_mplane = mtk_cam_vidioc_try_fmt,
	.vidioc_s_selection = mtk_cam_vidioc_s_selection,
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
	.vidioc_subscribe_event = v4l2_ctrl_subscribe_event,
	.vidioc_unsubscribe_event = v4l2_event_unsubscribe,
};

static const struct v4l2_ioctl_ops mtk_cam_v4l2_meta_cap_ioctl_ops = {
	.vidioc_querycap = mtk_cam_vidioc_querycap,
	.vidioc_enum_fmt_meta_cap = mtk_cam_vidioc_meta_enum_fmt,
	.vidioc_g_fmt_meta_cap = mtk_cam_vidioc_g_meta_fmt,
	.vidioc_s_fmt_meta_cap = mtk_cam_vidioc_g_meta_fmt,
	.vidioc_try_fmt_meta_cap = mtk_cam_vidioc_g_meta_fmt,
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
};

static const struct v4l2_ioctl_ops mtk_cam_v4l2_meta_out_ioctl_ops = {
	.vidioc_querycap = mtk_cam_vidioc_querycap,
	.vidioc_enum_fmt_meta_out = mtk_cam_vidioc_meta_enum_fmt,
	.vidioc_g_fmt_meta_out = mtk_cam_vidioc_g_meta_fmt,
	.vidioc_s_fmt_meta_out = mtk_cam_vidioc_g_meta_fmt,
	.vidioc_try_fmt_meta_out = mtk_cam_vidioc_g_meta_fmt,
	.vidioc_reqbufs = vb2_ioctl_reqbufs,
	.vidioc_create_bufs = vb2_ioctl_create_bufs,
	.vidioc_prepare_buf = vb2_ioctl_prepare_buf,
	.vidioc_querybuf = vb2_ioctl_querybuf,
	.vidioc_qbuf = vb2_ioctl_qbuf,
	.vidioc_dqbuf = vb2_ioctl_dqbuf,
	.vidioc_streamon = vb2_ioctl_streamon,
	.vidioc_streamoff = vb2_ioctl_streamoff,
	.vidioc_expbuf = vb2_ioctl_expbuf,
};

static const struct mtk_cam_format_desc stream_out_fmts[] = {
	/* This is a default image format */
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SBGGR8,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SBGGR8_1X8,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SBGGR10,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SBGGR10_1X10,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SBGGR10,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_MTISP_SBGGR10_1X10,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SBGGR10P,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SBGGR12,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SBGGR12_1X12,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SBGGR12,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_MTISP_SBGGR12_1X12,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SBGGR14,
			 .num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SBGGR14_1X14,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SBGGR14,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_MTISP_SBGGR14_1X14,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SGBRG8,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SGBRG8_1X8,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SGBRG10,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SGBRG10_1X10,
		}

	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SGBRG10,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_MTISP_SGBRG10_1X10,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SGBRG10P,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SGBRG12,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SGBRG12_1X12,
		}

	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SGBRG12,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_MTISP_SGBRG12_1X12,
		}

	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SGBRG14,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SGBRG14_1X14,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SGBRG14,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_MTISP_SGBRG14_1X14,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SGRBG8,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SGRBG8_1X8,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SGRBG10,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SGRBG10_1X10,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SGRBG10,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_MTISP_SGRBG10_1X10,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SGRBG10P,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SGRBG12,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SGRBG12_1X12,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SGRBG12,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_MTISP_SGRBG12_1X12,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SGRBG14,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SGRBG14_1X14,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SGRBG14,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_MTISP_SGRBG14_1X14,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SRGGB8,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SRGGB8_1X8,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SRGGB10,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SRGGB10_1X10,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SRGGB10,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_MTISP_SRGGB10_1X10,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SRGGB10P,
		},
	},

	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SRGGB12,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SRGGB12_1X12,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SRGGB12,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_MTISP_SRGGB12_1X12,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SRGGB14,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SRGGB14_1X14,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SRGGB14,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_MTISP_SRGGB14_1X14,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SBGGR16,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SBGGR16_1X16,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SGBRG16,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SGBRG16_1X16,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SGRBG16,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SGRBG16_1X16,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_SRGGB16,
			.num_planes = 1,
		},
		.pfmt = {
			.code = MEDIA_BUS_FMT_SRGGB16_1X16,
		}
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_BAYER8_UFBC,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_BAYER10_UFBC,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_BAYER12_UFBC,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = IMG_MAX_WIDTH,
			.height = IMG_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_BAYER14_UFBC,
		},
	},
};

static const struct mtk_cam_format_desc yuv_out_group1_fmts[] = {
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV12,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV21,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV12_10,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV21_10,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV12_10P,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV21_10P,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV12_12,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV21_12,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV12_12P,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV21_12P,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_YUV420,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV12_UFBC,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV21_UFBC,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV12_10_UFBC,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV21_10_UFBC,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV12_12_UFBC,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV21_12_UFBC,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SGRB8F,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SGRB10F,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP1_MAX_WIDTH,
			.height = YUV_GROUP1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_SGRB12F,
		},
	}
};

static const struct mtk_cam_format_desc yuv_out_group2_fmts[] = {
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP2_MAX_WIDTH,
			.height = YUV_GROUP2_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV12,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP2_MAX_WIDTH,
			.height = YUV_GROUP2_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV21,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP2_MAX_WIDTH,
			.height = YUV_GROUP2_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV12_10,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP2_MAX_WIDTH,
			.height = YUV_GROUP2_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV21_10,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP2_MAX_WIDTH,
			.height = YUV_GROUP2_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV12_10P,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP2_MAX_WIDTH,
			.height = YUV_GROUP2_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV21_10P,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP2_MAX_WIDTH,
			.height = YUV_GROUP2_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV12_12,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP2_MAX_WIDTH,
			.height = YUV_GROUP2_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV21_12,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP2_MAX_WIDTH,
			.height = YUV_GROUP2_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV12_12P,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = YUV_GROUP2_MAX_WIDTH,
			.height = YUV_GROUP2_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV21_12P,
		},
	}
};

static const struct mtk_cam_format_desc rzh1n2to1_out_fmts[] = {
	{
		.vfmt.fmt.pix_mp = {
			.width = RZH1N2TO1_MAX_WIDTH,
			.height = RZH1N2TO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV12,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = RZH1N2TO1_MAX_WIDTH,
			.height = RZH1N2TO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV21,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = RZH1N2TO1_MAX_WIDTH,
			.height = RZH1N2TO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV16,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = RZH1N2TO1_MAX_WIDTH,
			.height = RZH1N2TO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV61,
		},
	}
};

static const struct mtk_cam_format_desc rzh1n2to2_out_fmts[] = {
	{
		.vfmt.fmt.pix_mp = {
			.width = RZH1N2TO2_MAX_WIDTH,
			.height = RZH1N2TO2_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_YUYV,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = RZH1N2TO2_MAX_WIDTH,
			.height = RZH1N2TO2_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_YVYU,
		},
	}
};

static const struct mtk_cam_format_desc rzh1n2to3_out_fmts[] = {
	{
		.vfmt.fmt.pix_mp = {
			.width = RZH1N2TO3_MAX_WIDTH,
			.height = RZH1N2TO3_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV12,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = RZH1N2TO3_MAX_WIDTH,
			.height = RZH1N2TO3_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV21,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = RZH1N2TO3_MAX_WIDTH,
			.height = RZH1N2TO3_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV16,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = RZH1N2TO3_MAX_WIDTH,
			.height = RZH1N2TO3_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV61,
		},
	}
};

static const struct mtk_cam_format_desc drzs4no1_out_fmts[] = {
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO1_MAX_WIDTH,
			.height = DRZS4NO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_GREY,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO1_MAX_WIDTH,
			.height = DRZS4NO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV16,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO1_MAX_WIDTH,
			.height = DRZS4NO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV61,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO1_MAX_WIDTH,
			.height = DRZS4NO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV16_10,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO1_MAX_WIDTH,
			.height = DRZS4NO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV61_10,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO1_MAX_WIDTH,
			.height = DRZS4NO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV16_10P,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO1_MAX_WIDTH,
			.height = DRZS4NO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV61_10P,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO1_MAX_WIDTH,
			.height = DRZS4NO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV12,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO1_MAX_WIDTH,
			.height = DRZS4NO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV21,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO1_MAX_WIDTH,
			.height = DRZS4NO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV12_10,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO1_MAX_WIDTH,
			.height = DRZS4NO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_NV21_10,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO1_MAX_WIDTH,
			.height = DRZS4NO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV12_10P,
		},
	},
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO1_MAX_WIDTH,
			.height = DRZS4NO1_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_MTISP_NV21_10P,
		},
	},
};

static const struct mtk_cam_format_desc drzs4no2_out_fmts[] = {
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO2_MAX_WIDTH,
			.height = DRZS4NO2_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_GREY,
		},
	}
};

static const struct mtk_cam_format_desc drzs4no3_out_fmts[] = {
	{
		.vfmt.fmt.pix_mp = {
			.width = DRZS4NO3_MAX_WIDTH,
			.height = DRZS4NO3_MAX_HEIGHT,
			.pixelformat = V4L2_PIX_FMT_GREY,
		},
	}
};

#define MTK_RAW_TOTAL_OUTPUT_QUEUES 4

static const struct
mtk_cam_dev_node_desc output_queues[] = {
	{
		.id = MTK_RAW_META_IN,
		.name = "meta input",
		.cap = V4L2_CAP_META_OUTPUT,
		.buf_type = V4L2_BUF_TYPE_META_OUTPUT,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = false,
		/*
		 * RUBENS: force the non-smem path.  CONFIG_MTK_SCP is enabled (for the
		 * CCD remoteproc) but this port has no real SCP/CCD firmware backing
		 * the ISP meta queues, so .smem_alloc must stay off.  The smem path
		 * maps through cam->dev (camisp@1a000000) which has no IOMMU and
		 * therefore rejects the page-backed dma-bufs the HAL allocates
		 * (-EFAULT "contiguous chunk is too small" from
		 * mtk_cam_vb2_map_dmabuf).  The normal path maps through an
		 * IOMMU-mapped camera device instead.
		 */
		.smem_alloc = false,
		.need_cache_sync_on_prepare = true,
		.dma_port = MTKCAM_IPI_RAW_META_STATS_CFG,
		.default_fmt_idx = 0,
		.max_buf_count = 16,
		.ioctl_ops = &mtk_cam_v4l2_meta_out_ioctl_ops,
	},
	{
		.id = MTK_RAW_RAWI_2_IN,
		.name = "rawi 2",
		.cap = V4L2_CAP_VIDEO_OUTPUT_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_RAWI_2,
		.fmts = stream_out_fmts,
		.num_fmts = ARRAY_SIZE(stream_out_fmts),
		.default_fmt_idx = 0,
		.ioctl_ops = &mtk_cam_v4l2_vout_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = IMG_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = IMG_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_RAWI_3_IN,
		.name = "rawi 3",
		.cap = V4L2_CAP_VIDEO_OUTPUT_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,
		.link_flags = 0,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_RAWI_3,
		.fmts = stream_out_fmts,
		.num_fmts = ARRAY_SIZE(stream_out_fmts),
		.default_fmt_idx = 0,
		.ioctl_ops = &mtk_cam_v4l2_vout_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = IMG_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = IMG_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_RAWI_4_IN,
		.name = "rawi 4",
		.cap = V4L2_CAP_VIDEO_OUTPUT_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_OUTPUT_MPLANE,
		.link_flags = 0,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_RAWI_3, //todo: wait backend add MTKCAM_IPI_RAW_RAWI_4
		.fmts = stream_out_fmts,
		.num_fmts = ARRAY_SIZE(stream_out_fmts),
		.default_fmt_idx = 0,
		.ioctl_ops = &mtk_cam_v4l2_vout_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = IMG_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = IMG_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	}
};

static const char *output_queue_names[RAW_PIPELINE_NUM][MTK_RAW_TOTAL_OUTPUT_QUEUES] = {
	{"mtk-cam raw-0 meta-input", "mtk-cam raw-0 rawi-2",
	 "mtk-cam raw-0 rawi-3", "mtk-cam raw-0 rawi-4"},
	{"mtk-cam raw-1 meta-input", "mtk-cam raw-1 rawi-2",
	 "mtk-cam raw-1 rawi-3", "mtk-cam raw-1 rawi-4"},
	{"mtk-cam raw-2 meta-input", "mtk-cam raw-2 rawi-2",
	 "mtk-cam raw-2 rawi-3", "mtk-cam raw-2 rawi-4"},
};

struct mtk_cam_pad_ops source_pad_ops_default = {
	.set_pad_fmt = mtk_raw_set_src_pad_fmt_default,
	.set_pad_selection = mtk_raw_set_src_pad_selection_default,
};

struct mtk_cam_pad_ops source_pad_ops_yuv = {
	.set_pad_fmt = mtk_raw_set_src_pad_fmt_default,
	.set_pad_selection = mtk_raw_set_src_pad_selection_yuv,
};

struct mtk_cam_pad_ops source_pad_ops_drzs4no = {
	.set_pad_fmt = mtk_raw_set_src_pad_fmt_default,
	.set_pad_selection = mtk_raw_set_src_pad_selection_default,
};

struct mtk_cam_pad_ops source_pad_ops_rzh1n2 = {
	.set_pad_fmt = mtk_raw_set_src_pad_fmt_rzh1n2,
	.set_pad_selection = mtk_raw_set_src_pad_selection_default,
};
#ifndef PREISP
#define MTK_RAW_TOTAL_CAPTURE_QUEUES 15 //todo :check backend node size
#else
#define MTK_RAW_TOTAL_CAPTURE_QUEUES 20 //todo :check backend node size
#endif
static const struct
mtk_cam_dev_node_desc capture_queues[] = {
	{
		.id = MTK_RAW_MAIN_STREAM_OUT,
		.name = "imgo",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_IMGO,
		.fmts = stream_out_fmts,
		.num_fmts = ARRAY_SIZE(stream_out_fmts),
		.max_buf_count = 128, /* RUBENS: deep ring */
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_default,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = IMG_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = IMG_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_YUVO_1_OUT,
		.name = "yuvo 1",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_YUVO_1,
		.fmts = yuv_out_group1_fmts,
		.num_fmts = ARRAY_SIZE(yuv_out_group1_fmts),
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_yuv,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = YUV_GROUP1_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = YUV_GROUP1_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_YUVO_2_OUT,
		.name = "yuvo 2",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_YUVO_2,
		.fmts = yuv_out_group2_fmts,
		.num_fmts = ARRAY_SIZE(yuv_out_group2_fmts),
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_yuv,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = YUV_GROUP2_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = YUV_GROUP2_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_YUVO_3_OUT,
		.name = "yuvo 3",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_YUVO_3,
		.fmts = yuv_out_group1_fmts,
		.num_fmts = ARRAY_SIZE(yuv_out_group1_fmts),
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_yuv,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = YUV_GROUP1_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = YUV_GROUP1_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_YUVO_4_OUT,
		.name = "yuvo 4",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_YUVO_4,
		.fmts = yuv_out_group2_fmts,
		.num_fmts = ARRAY_SIZE(yuv_out_group2_fmts),
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_yuv,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = YUV_GROUP2_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = YUV_GROUP2_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_YUVO_5_OUT,
		.name = "yuvo 5",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_YUVO_5,
		.fmts = yuv_out_group2_fmts,
		.num_fmts = ARRAY_SIZE(yuv_out_group2_fmts),
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_yuv,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = YUV_GROUP2_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = YUV_GROUP2_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_DRZS4NO_1_OUT,
		.name = "drzs4no 1",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_DRZS4NO_1,
		.fmts = drzs4no1_out_fmts,
		.num_fmts = ARRAY_SIZE(drzs4no1_out_fmts),
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_drzs4no,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = DRZS4NO1_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = DRZS4NO1_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_DRZS4NO_2_OUT,
		.name = "drzs4no 2",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_DRZS4NO_2,
		.fmts = drzs4no2_out_fmts,
		.num_fmts = ARRAY_SIZE(drzs4no2_out_fmts),
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_drzs4no,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = DRZS4NO2_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = DRZS4NO2_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_DRZS4NO_3_OUT,
		.name = "drzs4no 3",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_DRZS4NO_3,
		.fmts = drzs4no3_out_fmts,
		.num_fmts = ARRAY_SIZE(drzs4no3_out_fmts),
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_drzs4no,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = DRZS4NO3_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = DRZS4NO3_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_RZH1N2TO_1_OUT,
		.name = "rzh1n2to 1",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_RZH1N2TO_1,
		.fmts = rzh1n2to1_out_fmts,
		.num_fmts = ARRAY_SIZE(rzh1n2to1_out_fmts),
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_rzh1n2,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = RZH1N2TO1_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = RZH1N2TO1_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_RZH1N2TO_2_OUT,
		.name = "rzh1n2to 2",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_RZH1N2TO_2,
		.fmts = rzh1n2to2_out_fmts,
		.num_fmts = ARRAY_SIZE(rzh1n2to2_out_fmts),
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_rzh1n2,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = RZH1N2TO2_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = RZH1N2TO2_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_RZH1N2TO_3_OUT,
		.name = "rzh1n2to 3",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_RZH1N2TO_3,
		.fmts = rzh1n2to3_out_fmts,
		.num_fmts = ARRAY_SIZE(rzh1n2to3_out_fmts),
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_rzh1n2,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = RZH1N2TO3_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = RZH1N2TO3_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_MAIN_STREAM_SV_1_OUT,
		.name = "sv imgo 1",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_CAMSV_MAIN_OUT,
		.fmts = stream_out_fmts,
		.num_fmts = ARRAY_SIZE(stream_out_fmts),
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_default,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = IMG_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = IMG_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_MAIN_STREAM_SV_2_OUT,
		.name = "sv imgo 2",
		.cap = V4L2_CAP_VIDEO_CAPTURE_MPLANE,
		.buf_type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = true,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_CAMSV_MAIN_OUT,
		.fmts = stream_out_fmts,
		.num_fmts = ARRAY_SIZE(stream_out_fmts),
		.default_fmt_idx = 0,
		.pad_ops = &source_pad_ops_default,
		.ioctl_ops = &mtk_cam_v4l2_vcap_ioctl_ops,
		.frmsizes = &(struct v4l2_frmsizeenum) {
			.index = 0,
			.type = V4L2_FRMSIZE_TYPE_CONTINUOUS,
			.stepwise = {
				.max_width = IMG_MAX_WIDTH,
				.min_width = IMG_MIN_WIDTH,
				.max_height = IMG_MAX_HEIGHT,
				.min_height = IMG_MIN_HEIGHT,
				.step_height = 1,
				.step_width = 1,
			},
		},
	},
	{
		.id = MTK_RAW_META_OUT_0,
		.name = "partial meta 0",
		.cap = V4L2_CAP_META_CAPTURE,
		.buf_type = V4L2_BUF_TYPE_META_CAPTURE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = false,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_RAW_META_STATS_0,
		.default_fmt_idx = 1,
		.max_buf_count = 16,
		.ioctl_ops = &mtk_cam_v4l2_meta_cap_ioctl_ops,
	},
	{
		.id = MTK_RAW_META_OUT_1,
		.name = "partial meta 1",
		.cap = V4L2_CAP_META_CAPTURE,
		.buf_type = V4L2_BUF_TYPE_META_CAPTURE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = false,
		.smem_alloc = false,
		.need_cache_sync_on_finish = true,
		.dma_port = MTKCAM_IPI_RAW_META_STATS_1,
		.default_fmt_idx = 2,
		.max_buf_count = 16,
		.ioctl_ops = &mtk_cam_v4l2_meta_cap_ioctl_ops,
	},
	{
		.id = MTK_RAW_META_OUT_2,
		.name = "partial meta 2",
		.cap = V4L2_CAP_META_CAPTURE,
		.buf_type = V4L2_BUF_TYPE_META_CAPTURE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = false,
		.smem_alloc = false,
		.need_cache_sync_on_finish = true,
		.dma_port = MTKCAM_IPI_RAW_META_STATS_2,
		.default_fmt_idx = 3,
		.max_buf_count = 16,
		.ioctl_ops = &mtk_cam_v4l2_meta_cap_ioctl_ops,
	},
	{
		.id = MTK_RAW_META_SV_OUT_0,
		.name = "external meta 0",
		.cap = V4L2_CAP_META_CAPTURE,
		.buf_type = V4L2_BUF_TYPE_META_CAPTURE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = false,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_CAMSV_MAIN_OUT,
		.fmts = stream_out_fmts,
		.default_fmt_idx = 0,
		.max_buf_count = 16,
		.ioctl_ops = &mtk_cam_v4l2_meta_cap_ioctl_ops,
	},
	{
		.id = MTK_RAW_META_SV_OUT_1,
		.name = "external meta 1",
		.cap = V4L2_CAP_META_CAPTURE,
		.buf_type = V4L2_BUF_TYPE_META_CAPTURE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = false,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_CAMSV_MAIN_OUT,
		.fmts = stream_out_fmts,
		.default_fmt_idx = 0,
		.max_buf_count = 16,
		.ioctl_ops = &mtk_cam_v4l2_meta_cap_ioctl_ops,
	},
	{
		.id = MTK_RAW_META_SV_OUT_2,
		.name = "external meta 2",
		.cap = V4L2_CAP_META_CAPTURE,
		.buf_type = V4L2_BUF_TYPE_META_CAPTURE,
		.link_flags = MEDIA_LNK_FL_ENABLED |  MEDIA_LNK_FL_IMMUTABLE,
		.image = false,
		.smem_alloc = false,
		.dma_port = MTKCAM_IPI_CAMSV_MAIN_OUT,
		.fmts = stream_out_fmts,
		.default_fmt_idx = 0,
		.max_buf_count = 16,
		.ioctl_ops = &mtk_cam_v4l2_meta_cap_ioctl_ops,
	},
};

static const char *capture_queue_names[RAW_PIPELINE_NUM][MTK_RAW_TOTAL_CAPTURE_QUEUES] = {
	{"mtk-cam raw-0 main-stream",
	 "mtk-cam raw-0 yuvo-1", "mtk-cam raw-0 yuvo-2",
	 "mtk-cam raw-0 yuvo-3", "mtk-cam raw-0 yuvo-4",
	 "mtk-cam raw-0 yuvo-5",
	 "mtk-cam raw-0 drzs4no-1", "mtk-cam raw-0 drzs4no-2", "mtk-cam raw-0 drzs4no-3",
	 "mtk-cam raw-0 rzh1n2to-1", "mtk-cam raw-0 rzh1n2to-2", "mtk-cam raw-0 rzh1n2to-3",
	 "mtk-cam raw-0 sv-imgo-1", "mtk-cam raw-0 sv-imgo-2",
	 "mtk-cam raw-0 partial-meta-0", "mtk-cam raw-0 partial-meta-1",
	 "mtk-cam raw-0 partial-meta-2",
	 "mtk-cam raw-0 ext-meta-0", "mtk-cam raw-0 ext-meta-1",
	 "mtk-cam raw-0 ext-meta-2"},

	{"mtk-cam raw-1 main-stream",
	 "mtk-cam raw-1 yuvo-1", "mtk-cam raw-1 yuvo-2",
	 "mtk-cam raw-1 yuvo-3", "mtk-cam raw-1 yuvo-4",
	 "mtk-cam raw-1 yuvo-5",
	 "mtk-cam raw-1 drzs4no-1", "mtk-cam raw-1 drzs4no-2", "mtk-cam raw-1 drzs4no-3",
	 "mtk-cam raw-1 rzh1n2to-1", "mtk-cam raw-1 rzh1n2to-2", "mtk-cam raw-1 rzh1n2to-3",
	 "mtk-cam raw-1 sv-imgo-1", "mtk-cam raw-1 sv-imgo-2",
	 "mtk-cam raw-1 partial-meta-0", "mtk-cam raw-1 partial-meta-1",
	 "mtk-cam raw-1 partial-meta-2",
	 "mtk-cam raw-1 ext-meta-0", "mtk-cam raw-1 ext-meta-1",
	 "mtk-cam raw-1 ext-meta-2"},

	{"mtk-cam raw-2 main-stream",
	 "mtk-cam raw-2 yuvo-1", "mtk-cam raw-2 yuvo-2",
	 "mtk-cam raw-2 yuvo-3", "mtk-cam raw-2 yuvo-4",
	 "mtk-cam raw-2 yuvo-5",
	 "mtk-cam raw-2 drzs4no-1", "mtk-cam raw-2 drzs4no-2", "mtk-cam raw-2 drzs4no-3",
	 "mtk-cam raw-2 rzh1n2to-1", "mtk-cam raw-2 rzh1n2to-2", "mtk-cam raw-2 rzh1n2to-3",
	 "mtk-cam raw-2 sv-imgo-1", "mtk-cam raw-2 sv-imgo-2",
	 "mtk-cam raw-2 partial-meta-0", "mtk-cam raw-2 partial-meta-1",
	 "mtk-cam raw-2 partial-meta-2",
	 "mtk-cam raw-2 ext-meta-0", "mtk-cam raw-2 ext-meta-1",
	 "mtk-cam raw-2 ext-meta-2"},
};

/* The helper to configure the device context */
static void mtk_raw_pipeline_queue_setup(struct mtk_raw_pipeline *pipe)
{
	unsigned int node_idx, i;

	if (WARN_ON(MTK_RAW_TOTAL_OUTPUT_QUEUES + MTK_RAW_TOTAL_CAPTURE_QUEUES
	    != MTK_RAW_TOTAL_NODES))
		return;

	node_idx = 0;

	/* Setup the output queue */
	for (i = 0; i < MTK_RAW_TOTAL_OUTPUT_QUEUES; i++) {
		pipe->vdev_nodes[node_idx].desc = output_queues[i];
		if (pipe->vdev_nodes[node_idx].desc.id == MTK_RAW_META_IN)
			pipe->vdev_nodes[node_idx].desc.fmts = mtk_cam_get_meta_fmts();
		pipe->vdev_nodes[node_idx++].desc.name =
			output_queue_names[pipe->id][i];
	}

	/* Setup the capture queue */
	for (i = 0; i < MTK_RAW_TOTAL_CAPTURE_QUEUES; i++) {
		pipe->vdev_nodes[node_idx].desc = capture_queues[i];
		if (pipe->vdev_nodes[node_idx].desc.id >= MTK_RAW_META_OUT_BEGIN &&
			pipe->vdev_nodes[node_idx].desc.id <= MTK_RAW_META_OUT_2)
			pipe->vdev_nodes[node_idx].desc.fmts = mtk_cam_get_meta_fmts();
		pipe->vdev_nodes[node_idx++].desc.name =
			capture_queue_names[pipe->id][i];
	}
}

static void mtk_raw_pipeline_ctrl_setup(struct mtk_raw_pipeline *pipe)
{
	struct v4l2_ctrl_handler *ctrl_hdlr;
	struct v4l2_ctrl *ctrl;
	struct device *dev = pipe->raw->devs[pipe->id];
	int ret = 0;

	ctrl_hdlr = &pipe->ctrl_handler;
	ret = v4l2_ctrl_handler_init(ctrl_hdlr, 5);
	if (ret) {
		dev_info(dev, "v4l2_ctrl_handler init failed\n");
		return;
	}
	mutex_init(&pipe->res_config.resource_lock);
	mutex_init(&pipe->try_res_config.resource_lock);
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &hwn_limit, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE |
			       V4L2_CTRL_FLAG_EXECUTE_ON_WRITE;
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &frz_limit, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE |
			       V4L2_CTRL_FLAG_EXECUTE_ON_WRITE;
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &bin_limit, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE |
			       V4L2_CTRL_FLAG_EXECUTE_ON_WRITE;
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &hwn, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE;
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &frz, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE;
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &bin, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE;
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &hsf, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE | V4L2_CTRL_FLAG_EXECUTE_ON_WRITE;
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &hwn_try, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE;
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &frz_try, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE;
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &bin_try, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE;
	v4l2_ctrl_new_custom(ctrl_hdlr, &res_plan_policy, NULL);
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &res_pixel_rate, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE;
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &frame_sync_id, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE |
			       V4L2_CTRL_FLAG_EXECUTE_ON_WRITE;
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &raw_path, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE |
			       V4L2_CTRL_FLAG_EXECUTE_ON_WRITE;

	v4l2_ctrl_new_std(ctrl_hdlr, &cam_ctrl_ops,
				    V4L2_CID_HBLANK, 0, 65535, 1, 0);
	v4l2_ctrl_new_std(ctrl_hdlr, &cam_ctrl_ops,
				    V4L2_CID_VBLANK, 0, 65535, 1, 0);

	/* pde module ctrl */
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_pde_info, NULL);

	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &mtk_feature, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE |
			V4L2_CTRL_FLAG_EXECUTE_ON_WRITE;

	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_res_update, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE |
			V4L2_CTRL_FLAG_EXECUTE_ON_WRITE;

	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &cfg_res_ctrl, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_VOLATILE |
			V4L2_CTRL_FLAG_EXECUTE_ON_WRITE;

	/* TG flash ctrls */
	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr, &mtk_cam_tg_flash_enable, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_EXECUTE_ON_WRITE;

	ctrl = v4l2_ctrl_new_custom(ctrl_hdlr,
		&mtk_camsys_hw_mode, NULL);
	if (ctrl)
		ctrl->flags |= V4L2_CTRL_FLAG_EXECUTE_ON_WRITE;

	v4l2_ctrl_new_custom(ctrl_hdlr, &mstream_exposure, NULL);
	pipe->res_config.hwn_limit_max = hwn_limit.def;
	pipe->res_config.frz_limit = frz_limit.def;
	pipe->res_config.bin_limit = bin_limit.def;
	pipe->res_config.res_plan = res_plan_policy.def;
	/* Vendor HAL conveys the raw seninf pixel mode through the resource
	 * control (2x mode = value 1); without it mtk_raw_resource_calc()
	 * leaves tgo_pxl_mode at 0 and the seninf mux runs at 1 pixel/clk,
	 * which overruns at 4640x3472@30 and starves the raw TG of VS.
	 * Default to the vendor value; a real resource control overrides it.
	 */
	pipe->res_config.tgo_pxl_mode = 1;
	pipe->res_config.tgo_pxl_mode_before_raw = 1;
	pipe->feature_pending = p_feature >= 0 ? p_feature : mtk_feature.def;
	pipe->sync_id = frame_sync_id.def;
	pipe->sensor_mode_update = cfg_res_update.def;
	memset(&pipe->pde_config, cfg_pde_info.def, sizeof(pipe->pde_config));
	pipe->subdev.ctrl_handler = ctrl_hdlr;
	pipe->hw_mode = mtk_camsys_hw_mode.def;
	pipe->hw_mode_pending = mtk_camsys_hw_mode.def;
}

static int mtk_raw_pipeline_register(unsigned int id, struct device *dev,
				     struct mtk_raw_pipeline *pipe,
			       struct v4l2_device *v4l2_dev)
{
	struct mtk_cam_device *cam = dev_get_drvdata(pipe->raw->cam_dev);
	struct v4l2_subdev *sd = &pipe->subdev;
	struct mtk_cam_video_device *video;
	unsigned int i;
	int ret;

	pipe->id = id;
#if defined(RUBENS_CAM) || defined(PEARL_CAM)
	pipe->dynamic_exposure_num_max = 1;
#else
        pipe->dynamic_exposure_num_max = 3;
#endif

	/* Initialize subdev */
	v4l2_subdev_init(sd, &mtk_raw_subdev_ops);
	sd->entity.function = MEDIA_ENT_F_PROC_VIDEO_PIXEL_FORMATTER;
	sd->entity.ops = &mtk_cam_media_entity_ops;
	sd->flags = V4L2_SUBDEV_FL_HAS_DEVNODE | V4L2_SUBDEV_FL_HAS_EVENTS;
	snprintf(sd->name, sizeof(sd->name),
		 "%s-%d", dev_driver_string(dev), pipe->id);
	v4l2_set_subdevdata(sd, pipe);
	mtk_raw_pipeline_ctrl_setup(pipe);
	dev_info(dev, "%s: %s\n", __func__, sd->name);

	ret = v4l2_device_register_subdev(v4l2_dev, sd);
	if (ret < 0) {
		dev_info(dev, "Failed to register subdev: %d\n", ret);
		return ret;
	}

	mtk_raw_pipeline_queue_setup(pipe);
	/* setup pads of raw pipeline */
	for (i = 0; i < ARRAY_SIZE(pipe->pads); i++) {
		pipe->pads[i].flags = i < MTK_RAW_SOURCE_BEGIN ?
			MEDIA_PAD_FL_SINK : MEDIA_PAD_FL_SOURCE;
	}

	media_entity_pads_init(&sd->entity, ARRAY_SIZE(pipe->pads), pipe->pads);

	/* setup video node */
	for (i = 0; i < ARRAY_SIZE(pipe->vdev_nodes); i++) {
		video = pipe->vdev_nodes + i;

		switch (pipe->id) {
		case MTKCAM_SUBDEV_RAW_0:
		case MTKCAM_SUBDEV_RAW_1:
		case MTKCAM_SUBDEV_RAW_2:
			video->uid.pipe_id = pipe->id;
			break;
		default:
			dev_dbg(dev, "invalid pipe id\n");
			return -EINVAL;
		}

		video->uid.id = video->desc.dma_port;
		video->ctx = &cam->ctxs[id];
		ret = mtk_cam_video_register(video, v4l2_dev);
		if (ret)
			goto fail_unregister_video;

		if (V4L2_TYPE_IS_OUTPUT(video->desc.buf_type))
			ret = media_create_pad_link(&video->vdev.entity, 0,
						    &sd->entity,
						    video->desc.id,
						    video->desc.link_flags);
		else
			ret = media_create_pad_link(&sd->entity,
						    video->desc.id,
						    &video->vdev.entity, 0,
						    video->desc.link_flags);

		if (ret)
			goto fail_unregister_video;
	}

	return 0;

fail_unregister_video:
	for (i = i - 1; i >= 0; i--)
		mtk_cam_video_unregister(pipe->vdev_nodes + i);

	return ret;
}

static void mtk_raw_pipeline_unregister(struct mtk_raw_pipeline *pipe)
{
	unsigned int i;

	for (i = 0; i < ARRAY_SIZE(pipe->vdev_nodes); i++)
		mtk_cam_video_unregister(pipe->vdev_nodes + i);
	v4l2_ctrl_handler_free(&pipe->ctrl_handler);
	mutex_destroy(&pipe->res_config.resource_lock);
	v4l2_device_unregister_subdev(&pipe->subdev);
	media_entity_cleanup(&pipe->subdev.entity);
}

int mtk_raw_setup_dependencies(struct mtk_raw *raw)
{
	struct device *dev = raw->cam_dev;
	struct mtk_cam_device *cam_dev = dev_get_drvdata(dev);
	struct device *consumer, *supplier;
	struct device_link *link;
	struct mtk_raw_device *raw_dev;
	struct mtk_yuv_device *yuv_dev;
	int i;

	for (i = 0; i < cam_dev->num_raw_drivers; i++) {
		consumer = raw->devs[i];
		supplier = raw->yuvs[i];
		if (!consumer || !supplier) {
			dev_info(dev, "failed to get raw/yuv dev for id %d\n", i);
			continue;
		}

		raw_dev = dev_get_drvdata(consumer);
		yuv_dev = dev_get_drvdata(supplier);
		raw_dev->yuv_base = yuv_dev->base;
		raw_dev->yuv_base_inner = yuv_dev->base_inner;

		link = device_link_add(consumer, supplier,
				       DL_FLAG_AUTOREMOVE_CONSUMER |
				       DL_FLAG_PM_RUNTIME);
		if (!link) {
			dev_info(dev, "Unable to create link between %s and %s\n",
				 dev_name(consumer), dev_name(supplier));
			return -ENODEV;
		}
	}

	return 0;
}

int mtk_raw_register_entities(struct mtk_raw *raw, struct v4l2_device *v4l2_dev)
{
	struct device *dev = raw->cam_dev;
	struct mtk_cam_device *cam_dev = dev_get_drvdata(dev);
	unsigned int i;
	int ret;

	for (i = 0; i < cam_dev->num_raw_drivers; i++) {
		struct mtk_raw_pipeline *pipe = raw->pipelines + i;

		pipe->raw = raw;
		memset(pipe->cfg, 0, sizeof(*pipe->cfg));
		ret = mtk_raw_pipeline_register(MTKCAM_SUBDEV_RAW_0 + i,
						raw->devs[i],
						raw->pipelines + i, v4l2_dev);
		if (ret)
			return ret;
	}
	return 0;
}

void mtk_raw_unregister_entities(struct mtk_raw *raw)
{
	struct device *dev = raw->cam_dev;
	struct mtk_cam_device *cam_dev = dev_get_drvdata(dev);
	unsigned int i;

	for (i = 0; i < cam_dev->num_raw_drivers; i++)
		mtk_raw_pipeline_unregister(raw->pipelines + i);
}

static int mtk_raw_component_bind(struct device *dev, struct device *master,
				  void *data)
{
	struct mtk_raw_device *raw_dev = dev_get_drvdata(dev);
	struct mtk_cam_device *cam_dev = data;
	struct mtk_raw *raw = &cam_dev->raw;

	dev_info(dev, "%s: id=%d\n", __func__, raw_dev->id);

	raw_dev->cam = cam_dev;
	raw->devs[raw_dev->id] = dev;
	raw->cam_dev = cam_dev->dev;

	return 0;
}

static void mtk_raw_component_unbind(struct device *dev, struct device *master,
				     void *data)
{
	struct mtk_raw_device *raw_dev = dev_get_drvdata(dev);
	struct mtk_cam_device *cam_dev = data;
	struct mtk_raw *raw = &cam_dev->raw;

	dev_info(dev, "%s\n", __func__);

	raw_dev->cam = NULL;
	raw_dev->pipeline = NULL;
	raw->devs[raw_dev->id] = NULL;
}

static const struct component_ops mtk_raw_component_ops = {
	.bind = mtk_raw_component_bind,
	.unbind = mtk_raw_component_unbind,
};

static int mtk_raw_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_raw_device *raw_dev;
	int ret;

	dev_info(dev, "%s\n", __func__);

	raw_dev = devm_kzalloc(dev, sizeof(*raw_dev), GFP_KERNEL);
	if (!raw_dev)
		return -ENOMEM;

	raw_dev->dev = dev;
	dev_set_drvdata(dev, raw_dev);

	ret = mtk_raw_of_probe(pdev, raw_dev);
	if (ret)
		return ret;

	/* K50: the stock 8-message ring overflows whenever the threaded IRQ
	 * handler is slowed down (console printing, debug dumps) and the
	 * dropped CQ/FRAME_DONE messages then stall the pipeline for good.
	 * Give it 256 entries (~12 KiB) so bursts are absorbed.
	 */
	raw_dev->fifo_size =
		roundup_pow_of_two(256 * sizeof(struct mtk_camsys_irq_info));

	raw_dev->msg_buffer = devm_kzalloc(dev, raw_dev->fifo_size, GFP_KERNEL);
	if (!raw_dev->msg_buffer)
		return -ENOMEM;

	pm_runtime_enable(dev);

	return component_add(dev, &mtk_raw_component_ops);
}

static void mtk_raw_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_raw_device *raw_dev = dev_get_drvdata(dev);
	int i;

	dev_info(dev, "%s\n", __func__);

	/* K50: stop the register sampler before the devstruct goes away */
	if (rubens_tgs_dev == raw_dev) {
		cancel_delayed_work_sync(&rubens_tgs_work);
		rubens_tgs_dev = NULL;
		rubens_tgs_left = 0;
	}

	unregister_pm_notifier(&raw_dev->pm_notifier);

	pm_runtime_disable(dev);
	component_del(dev, &mtk_raw_component_ops);

	for (i = 0; i < raw_dev->num_clks; i++)
		clk_put(raw_dev->clks[i]);
}

static int mtk_raw_runtime_suspend(struct device *dev)
{
	struct mtk_raw_device *drvdata = dev_get_drvdata(dev);
	int i;

	dev_dbg(dev, "%s:disable clock\n", __func__);

	disable_irq(drvdata->irq);

	reset(drvdata);

	for (i = 0; i < drvdata->num_clks; i++)
		clk_disable_unprepare(drvdata->clks[i]);

	return 0;
}

static int mtk_raw_runtime_resume(struct device *dev)
{
	struct mtk_raw_device *drvdata = dev_get_drvdata(dev);
	int i, ret;

	/* reset_msgfifo before enable_irq */
	ret = reset_msgfifo(drvdata);
	if (ret)
		return ret;

	enable_irq(drvdata->irq);

	dev_dbg(dev, "%s:enable clock\n", __func__);

	for (i = 0; i < drvdata->num_clks; i++) {
		ret = clk_prepare_enable(drvdata->clks[i]);
		if (ret) {
			dev_info(dev, "enable failed at clk #%d, ret = %d\n",
				 i, ret);
			i--;
			while (i >= 0)
				clk_disable_unprepare(drvdata->clks[i--]);

			return ret;
		}
	}

	reset(drvdata);

	return 0;
}

static const struct dev_pm_ops mtk_raw_pm_ops = {
	SET_RUNTIME_PM_OPS(mtk_raw_runtime_suspend, mtk_raw_runtime_resume,
			   NULL)
};

static const struct of_device_id mtk_raw_of_ids[] = {
	{.compatible = "mediatek,cam-raw",},
	{}
};
MODULE_DEVICE_TABLE(of, mtk_raw_of_ids);

struct platform_driver mtk_cam_raw_driver = {
	.probe   = mtk_raw_probe,
	.remove  = mtk_raw_remove,
	.driver  = {
		.name  = "mtk-cam raw",
		.of_match_table = of_match_ptr(mtk_raw_of_ids),
		.pm     = &mtk_raw_pm_ops,
	}
};

static int mtk_yuv_component_bind(struct device *dev, struct device *master,
				  void *data)
{
	struct mtk_yuv_device *drvdata = dev_get_drvdata(dev);
	struct mtk_cam_device *cam_dev = data;
	struct mtk_raw *raw = &cam_dev->raw;

	dev_info(dev, "%s: id=%d\n", __func__, drvdata->id);
	raw->yuvs[drvdata->id] = dev;

	return 0;
}

static void mtk_yuv_component_unbind(struct device *dev, struct device *master,
				     void *data)
{
	struct mtk_yuv_device *drvdata = dev_get_drvdata(dev);
	struct mtk_cam_device *cam_dev = data;
	struct mtk_raw *raw = &cam_dev->raw;

	dev_info(dev, "%s\n", __func__);
	raw->yuvs[drvdata->id] = NULL;
}

static const struct component_ops mtk_yuv_component_ops = {
	.bind = mtk_yuv_component_bind,
	.unbind = mtk_yuv_component_unbind,
};

static int p_yuv_irq_dbg = 0;
module_param(p_yuv_irq_dbg, int, 0644);
MODULE_PARM_DESC(p_yuv_irq_dbg, "K50: log what the YUV IRQ sees (stat/SOF/int2/4/5)");
static atomic_t rubens_yuv_irq_cnt = ATOMIC_INIT(0);

static irqreturn_t mtk_irq_yuv(int irq, void *data)
{
	struct mtk_yuv_device *drvdata = (struct mtk_yuv_device *)data;
	struct device *dev = drvdata->dev;

	unsigned int irq_status, err_status, dma_done_status;
	unsigned int drop_status, dma_ofl_status;

	irq_status =
		readl_relaxed(drvdata->base + REG_CTL_RAW_INT_STAT);
	dma_done_status =
		readl_relaxed(drvdata->base + REG_CTL_RAW_INT2_STAT);
	drop_status =
		readl_relaxed(drvdata->base + REG_CTL_RAW_INT4_STAT);
	dma_ofl_status =
		readl_relaxed(drvdata->base + REG_CTL_RAW_INT5_STAT);

	err_status = irq_status & 0x4; // bit2: DMA_ERR

	if (unlikely(debug_raw))
		dev_dbg(dev, "YUV-INT:0x%x(err:0x%x) INT2/4/5 0x%x/0x%x/0x%x\n",
			irq_status, err_status,
			dma_done_status, drop_status, dma_ofl_status);

	/* K50 (12-10): count what the YUV IRQ actually sees.  The vendor's YUV
	 * bank never gets a frame-processing path in this port, so the first
	 * question is whether the IRQ fires at all and whether SOF is asserted.
	 */
	if (p_yuv_irq_dbg) {
		unsigned int n = atomic_inc_return(&rubens_yuv_irq_cnt);

		if ((n % 20) == 1)
			dev_info(dev,
				 "RUBENS-YUVIRQ n=%u stat=0x%x(SOF=%u) int2=0x%x int4=0x%x int5=0x%x\n",
				 n, irq_status,
				 !!(irq_status & SOF_INT_ST),
				 dma_done_status, drop_status, dma_ofl_status);
	}

	/* trace */
	if (irq_status || dma_done_status)
		MTK_CAM_TRACE(HW_IRQ, "%s: irq=0x%08x dmao=0x%08x has_err=%d",
			      dev_name(dev),
			      irq_status, dma_done_status, !!err_status);

	if (drop_status)
		MTK_CAM_TRACE(HW_IRQ, "%s: drop=0x%08x",
			      dev_name(dev), drop_status);

	return IRQ_HANDLED;
}

static int mtk_yuv_pm_suspend_prepare(struct mtk_yuv_device *dev)
{
	int ret;

	dev_dbg(dev->dev, "- %s\n", __func__);

	if (pm_runtime_suspended(dev->dev))
		return 0;

	/* Force ISP HW to idle */
	ret = pm_runtime_force_suspend(dev->dev);
	return ret;
}

static int mtk_yuv_pm_post_suspend(struct mtk_yuv_device *dev)
{
	int ret;

	dev_dbg(dev->dev, "- %s\n", __func__);

	if (pm_runtime_suspended(dev->dev))
		return 0;

	/* Force ISP HW to resume */
	ret = pm_runtime_force_resume(dev->dev);
	if (ret)
		return ret;

	return 0;
}

static int yuv_pm_notifier(struct notifier_block *nb,
							unsigned long action, void *data)
{
	struct mtk_yuv_device *yuv_dev =
			container_of(nb, struct mtk_yuv_device, pm_notifier);

	switch (action) {
	case PM_SUSPEND_PREPARE:
		mtk_yuv_pm_suspend_prepare(yuv_dev);
		break;
	case PM_POST_SUSPEND:
		mtk_yuv_pm_post_suspend(yuv_dev);
		break;
	default:
		break;
	}

	return NOTIFY_OK;
}

static int mtk_yuv_of_probe(struct platform_device *pdev,
			    struct mtk_yuv_device *drvdata)
{
	struct device *dev = &pdev->dev;
	struct platform_device *larb_pdev;
	struct device_node *larb_node;
	struct device_link *link;
	struct resource *res;
	unsigned int i;
	int irq, clks, larbs, ret;

	ret = of_property_read_u32(dev->of_node, "mediatek,cam-id",
				   &drvdata->id);
	if (ret) {
		dev_dbg(dev, "missing camid property\n");
		return ret;
	}

	if (dma_set_mask_and_coherent(dev, DMA_BIT_MASK(34)))
		dev_info(dev, "%s: No suitable DMA available\n", __func__);

	if (!dev->dma_parms) {
		dev->dma_parms =
			devm_kzalloc(dev, sizeof(*dev->dma_parms), GFP_KERNEL);
		if (!dev->dma_parms)
			return -ENOMEM;
	}

	if (dev->dma_parms)
		dma_set_max_seg_size(dev, UINT_MAX);

	/* base outer register */
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "base");
	if (!res) {
		dev_info(dev, "failed to get mem\n");
		return -ENODEV;
	}

	drvdata->base = devm_ioremap_resource(dev, res);
	if (IS_ERR(drvdata->base)) {
		dev_dbg(dev, "failed to map register base\n");
		return PTR_ERR(drvdata->base);
	}

	/* base inner register */
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, "inner_base");
	if (!res) {
		dev_dbg(dev, "failed to get mem\n");
		return -ENODEV;
	}

	drvdata->base_inner = devm_ioremap_resource(dev, res);
	if (IS_ERR(drvdata->base_inner)) {
		dev_dbg(dev, "failed to map register inner base\n");
		return PTR_ERR(drvdata->base_inner);
	}

	irq = platform_get_irq(pdev, 0);
	if (irq < 0) {
		dev_dbg(dev, "failed to get irq\n");
		return -ENODEV;
	}

	ret = devm_request_irq(dev, irq, mtk_irq_yuv, 0,
			       dev_name(dev), drvdata);
	if (ret) {
		dev_dbg(dev, "failed to request irq=%d\n", irq);
		return ret;
	}
	dev_dbg(dev, "registered irq=%d\n", irq);


	clks = of_count_phandle_with_args(pdev->dev.of_node, "clocks",
			"#clock-cells");

	drvdata->num_clks  = (clks == -ENOENT) ? 0:clks;
	dev_info(dev, "clk_num:%d\n", drvdata->num_clks);

	if (drvdata->num_clks) {
		drvdata->clks = devm_kcalloc(dev,
					     drvdata->num_clks, sizeof(*drvdata->clks),
					     GFP_KERNEL);
		if (!drvdata->clks)
			return -ENOMEM;
	}

	for (i = 0; i < drvdata->num_clks; i++) {
		drvdata->clks[i] = of_clk_get(pdev->dev.of_node, i);
		if (IS_ERR(drvdata->clks[i])) {
			dev_info(dev, "failed to get clk %d\n", i);
			return -ENODEV;
		}
	}

	larbs = of_count_phandle_with_args(
					pdev->dev.of_node, "mediatek,larbs", NULL);
	dev_info(dev, "larb_num:%d\n", larbs);
	if (larbs < 0)	/* K50 port fix, see mtk_raw_of_probe() above. */
		larbs = 0;

	drvdata->larb_pdev = NULL;
	for (i = 0; i < larbs; i++) {
		larb_node = of_parse_phandle(
					pdev->dev.of_node, "mediatek,larbs", i);
		if (!larb_node) {
			dev_info(dev, "failed to get larb id\n");
			continue;
		}

		larb_pdev = of_find_device_by_node(larb_node);
		if (WARN_ON(!larb_pdev)) {
			of_node_put(larb_node);
			dev_info(dev, "failed to get larb pdev\n");
			continue;
		}
		of_node_put(larb_node);

		link = device_link_add(dev, &larb_pdev->dev,
						DL_FLAG_PM_RUNTIME | DL_FLAG_STATELESS);
		if (!link)
			dev_info(dev, "unable to link smi larb%d\n", i);
		else
			drvdata->larb_pdev = larb_pdev;
	}

#ifdef CONFIG_PM_SLEEP
	drvdata->pm_notifier.notifier_call = yuv_pm_notifier;
	ret = register_pm_notifier(&drvdata->pm_notifier);
	if (ret) {
		dev_info(dev, "failed to register notifier block.\n");
		return ret;
	}
#endif

	return 0;
}

static int mtk_yuv_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_yuv_device *drvdata;
	int ret;

	dev_info(dev, "%s\n", __func__);

	drvdata = devm_kzalloc(dev, sizeof(*drvdata), GFP_KERNEL);
	if (!drvdata)
		return -ENOMEM;

	drvdata->dev = dev;
	dev_set_drvdata(dev, drvdata);

	ret = mtk_yuv_of_probe(pdev, drvdata);
	if (ret) {
		dev_info(dev, "mtk_yuv_of_probe failed\n");
		return ret;
	}

	pm_runtime_enable(dev);

	return component_add(dev, &mtk_yuv_component_ops);
}

static void mtk_yuv_remove(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct mtk_yuv_device *drvdata = dev_get_drvdata(dev);
	int i;

	dev_info(dev, "%s\n", __func__);

	unregister_pm_notifier(&drvdata->pm_notifier);

	pm_runtime_disable(dev);
	component_del(dev, &mtk_yuv_component_ops);

	for (i = 0; i < drvdata->num_clks; i++)
		clk_put(drvdata->clks[i]);
}

/* driver for yuv part */
static int mtk_yuv_runtime_suspend(struct device *dev)
{
	struct mtk_yuv_device *drvdata = dev_get_drvdata(dev);
	int i;

	dev_info(dev, "%s:disable clock\n", __func__);

	for (i = 0; i < drvdata->num_clks; i++)
		clk_disable_unprepare(drvdata->clks[i]);

	return 0;
}

static int mtk_yuv_runtime_resume(struct device *dev)
{
	struct mtk_yuv_device *drvdata = dev_get_drvdata(dev);
	int i, ret;

	dev_info(dev, "%s:enable clock\n", __func__);

	for (i = 0; i < drvdata->num_clks; i++) {
		ret = clk_prepare_enable(drvdata->clks[i]);
		if (ret) {
			dev_info(dev, "enable failed at clk #%d, ret = %d\n",
				 i, ret);
			i--;
			while (i >= 0)
				clk_disable_unprepare(drvdata->clks[i--]);

			return ret;
		}
	}

	return 0;
}

#ifdef CAMSYS_TF_DUMP_71_1
/* Global iommu fault hook: mainline mtk_iommu.c calls this on every
 * translation fault. Route to the per-device dump for raw A (the only
 * device doing CQ fetches in the current bring-up).
 */
void mtk_cam_translation_fault_hook(int larb, int port, u64 iova)
{
	struct mtk_raw_device *raw_dev;
	struct platform_device *pdev;
	struct device *dev;
	char buf[1400];

	if (!((larb == 0 && port == 2) || (larb == 0 && port == 14)))
		return;
	pr_info("[RUBENS-TF] hook fired larb=%d port=%d iova=0x%llx\n",
		larb, port, iova);

	dev = bus_find_device_by_name(&platform_bus_type, NULL,
				      "1a030000.cam_raw_a");
	if (!dev)
		return;
	pdev = to_platform_device(dev);
	raw_dev = platform_get_drvdata(pdev);

	/* larb0/port14 is the CAM_YUV output. Dump every channel base for the
	 * first few faults so the bad channel is identifiable. This must NOT
	 * depend on p_yuv: p_yuv replays the vendor page-5 table (a separate,
	 * riskier experiment), while the fault happens on the stock path too.
	 */
	if (raw_dev && larb == 0 && port == 14) {
		static int yuv_tf_dump;

		if (yuv_tf_dump < 8) {
			yuv_tf_dump++;
			rubens_yuv_probe_regs(raw_dev, buf, sizeof(buf));
			pr_info("[RUBENS-TF] YUVDMA #%d %s\n", yuv_tf_dump, buf);
		}
	}

	if (raw_dev && larb == 0 && port == 2)
		/* LARB16 port 2 = CQI_R2; the callback's switch matches the
		 * MTK_M4U_PORT_ID encoding (larb << 5 | port).
		 */
		mtk_cam_translation_fault_callback((16 << 5) | 2,
						   (dma_addr_t)iova,
						   raw_dev);
	put_device(dev);
}

int mtk_cam_translation_fault_callback(int port, dma_addr_t mva, void *data)
{
#define REG_YSIZE_OFFSET	0x14
#define REG_STRDIE_OFFSET	0x18

	struct mtk_raw_device *raw_dev = (struct mtk_raw_device *)data;
	struct device *dev = raw_dev->dev;
	struct mtk_cam_ctx *ctx;
	struct mtk_cam_request_stream_data *s_data;

	unsigned int dequeued_frame_seq_no_inner;
	unsigned int rawi_inner_addr, rawi_inner_addr_msb;
	unsigned int inner_addr, inner_addr_msb, size;
	unsigned int stride, ysize;
	int i;

	dequeued_frame_seq_no_inner =
		readl_relaxed(raw_dev->base_inner + REG_FRAME_SEQ_NUM);

	if (atomic_read(&raw_dev->vf_en) == 0)
		dequeued_frame_seq_no_inner = 1;

	ctx = mtk_cam_find_ctx(raw_dev->cam, &raw_dev->pipeline->subdev.entity);
	s_data = mtk_cam_get_req_s_data(ctx, ctx->stream_id, dequeued_frame_seq_no_inner);

	dev_info(dev, "=================== [CAMSYS M4U] Dump Begin ==================\n");

	dev_info(dev, "M4U TF port %d iova %pad frame_seq_no %d raw id %d vf %d\n",
		port, &mva, dequeued_frame_seq_no_inner, raw_dev->id, atomic_read(&raw_dev->vf_en));

	dev_info(dev, "feature_active 0x%x feature_pending 0x%x\n",
		ctx->pipe->feature_active, ctx->pipe->feature_pending);

	dev_info(dev, "--Outer FBC\n");
	mtk_cam_raw_dump_fbc(raw_dev->dev, raw_dev->base, raw_dev->yuv_base);
	dev_info(dev, "--Inner FBC\n");
	mtk_cam_raw_dump_fbc(raw_dev->dev, raw_dev->base_inner, raw_dev->yuv_base_inner);

	dev_info(raw_dev->dev,
		 "[Outter] TG PATHCFG/SENMODE FRMSIZE/R GRABPXL/LIN:%x/%x %x/%x %x/%x\n",
		 readl_relaxed(raw_dev->base + REG_TG_PATH_CFG),
		 readl_relaxed(raw_dev->base + REG_TG_SEN_MODE),
		 readl_relaxed(raw_dev->base + REG_TG_FRMSIZE_ST),
		 readl_relaxed(raw_dev->base + REG_TG_FRMSIZE_ST_R),
		 readl_relaxed(raw_dev->base + REG_TG_SEN_GRAB_PXL),
		 readl_relaxed(raw_dev->base + REG_TG_SEN_GRAB_LIN));
	dev_info(raw_dev->dev,
		 "[Inner] TG PATHCFG/SENMODE FRMSIZE/R GRABPXL/LIN:%x/%x %x/%x %x/%x\n",
		 readl_relaxed(raw_dev->base_inner + REG_TG_PATH_CFG),
		 readl_relaxed(raw_dev->base_inner + REG_TG_SEN_MODE),
		 readl_relaxed(raw_dev->base_inner + REG_TG_FRMSIZE_ST),
		 readl_relaxed(raw_dev->base_inner + REG_TG_FRMSIZE_ST_R),
		 readl_relaxed(raw_dev->base_inner + REG_TG_SEN_GRAB_PXL),
		 readl_relaxed(raw_dev->base_inner + REG_TG_SEN_GRAB_LIN));
	dev_info(raw_dev->dev,
		 "REQ RAW/2/3 DMA/2:%08x/%08x/%08x/%08x/%08x\n",
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD_REQ_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD2_REQ_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD3_REQ_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD5_REQ_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD6_REQ_STAT));
	dev_info(raw_dev->dev,
		 "RDY RAW/2/3 DMA/2:%08x/%08x/%08x/%08x/%08x\n",
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD_RDY_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD2_RDY_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD3_RDY_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD5_RDY_STAT),
		 readl_relaxed(raw_dev->base + REG_CTL_RAW_MOD6_RDY_STAT));
	dev_info(raw_dev->dev,
		 "REQ YUV/2/3/4 WDMA:%08x/%08x/%08x/%08x/%08x\n",
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD_REQ_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD2_REQ_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD3_REQ_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD4_REQ_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD5_REQ_STAT));
	dev_info(raw_dev->dev,
		 "RDY YUV/2/3/4 WDMA:%08x/%08x/%08x/%08x/%08x\n",
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD_RDY_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD2_RDY_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD3_RDY_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD4_RDY_STAT),
		 readl_relaxed(raw_dev->yuv_base + REG_CTL_RAW_MOD5_RDY_STAT));

	switch (port) {
	case M4U_PORT_L16_CAM2_CQI_R1:
	case M4U_PORT_L27_CAM2_CQI_R1:
	case M4U_PORT_L28_CAM2_CQI_R1:
	case M4U_PORT_L16_CAM2_CQI_R2:
	case M4U_PORT_L27_CAM2_CQI_R2:
	case M4U_PORT_L28_CAM2_CQI_R2:
		// M4U_PORT CAM2_CQI_R1 + CAM2_CQI_R2
		inner_addr =
				readl_relaxed(raw_dev->base_inner + REG_CQ_THR0_BASEADDR);
		inner_addr_msb =
				readl_relaxed(raw_dev->base_inner + REG_CQ_THR0_BASEADDR_MSB);
		size = readl_relaxed(raw_dev->base_inner + REG_CQ_THR0_DESC_SIZE);
		dev_info(raw_dev->dev,
			 "CQ_THR0_inner_addr_msb:0x%x, CQ_THR0_inner_addr:%08x, size:0x%x\n",
			inner_addr_msb, inner_addr, size);

		inner_addr =
				readl_relaxed(raw_dev->base_inner + REG_CQ_SUB_THR0_BASEADDR_2);
		inner_addr_msb =
				readl_relaxed(raw_dev->base_inner + REG_CQ_SUB_THR0_BASEADDR_MSB_2);
		size = readl_relaxed(raw_dev->base_inner + REG_CQ_SUB_THR0_DESC_SIZE_2);
		dev_info(raw_dev->dev,
			 "CQ_SUB_THR0_2: inner_addr_msb:0x%x, inner_addr:%08x, size:0x%x\n",
			inner_addr_msb, inner_addr, size);

		/* Extended probe: dump every CQ fetch-pointer bank we know of,
		 * outer and inner, to find the one the SCQ DB-load fetch actually
		 * samples (it reads iova=0 while all programmed pointers look
		 * valid).
		 */
		dev_info(raw_dev->dev,
			 "--CQ outer: EN=%08x THR0_CTL=%08x SUB_CTL=%08x SUBCQEN=%08x period=%08x\n",
			 readl_relaxed(raw_dev->base + REG_CQ_EN),
			 readl_relaxed(raw_dev->base + REG_CQ_THR0_CTL),
			 readl_relaxed(raw_dev->base + REG_CQ_SUB_THR0_CTL),
			 readl_relaxed(raw_dev->base + REG_CQ_SUB_CQ_EN),
			 readl_relaxed(raw_dev->base + REG_SCQ_START_PERIOD));
		dev_info(raw_dev->dev,
			 "--CQ inner: EN=%08x THR0_CTL=%08x SUB_CTL=%08x SUBCQEN=%08x period=%08x\n",
			 readl_relaxed(raw_dev->base_inner + REG_CQ_EN),
			 readl_relaxed(raw_dev->base_inner + REG_CQ_THR0_CTL),
			 readl_relaxed(raw_dev->base_inner + REG_CQ_SUB_THR0_CTL),
			 readl_relaxed(raw_dev->base_inner + REG_CQ_SUB_CQ_EN),
			 readl_relaxed(raw_dev->base_inner + REG_SCQ_START_PERIOD));

		dev_info(raw_dev->dev,
			 "THR0 outer b/msb/size=%08x/%x/%x  inner=%08x/%x/%x\n",
			 readl_relaxed(raw_dev->base + REG_CQ_THR0_BASEADDR),
			 readl_relaxed(raw_dev->base + REG_CQ_THR0_BASEADDR_MSB),
			 readl_relaxed(raw_dev->base + REG_CQ_THR0_DESC_SIZE),
			 readl_relaxed(raw_dev->base_inner + REG_CQ_THR0_BASEADDR),
			 readl_relaxed(raw_dev->base_inner + REG_CQ_THR0_BASEADDR_MSB),
			 readl_relaxed(raw_dev->base_inner + REG_CQ_THR0_DESC_SIZE));
		dev_info(raw_dev->dev,
			 "SUB1 outer b/msb/size=%08x/%x/%x  inner=%08x/%x/%x\n",
			 readl_relaxed(raw_dev->base + REG_CQ_SUB_THR0_BASEADDR_1),
			 readl_relaxed(raw_dev->base + REG_CQ_SUB_THR0_BASEADDR_MSB_1),
			 readl_relaxed(raw_dev->base + REG_CQ_SUB_THR0_DESC_SIZE_1),
			 readl_relaxed(raw_dev->base_inner + REG_CQ_SUB_THR0_BASEADDR_1),
			 readl_relaxed(raw_dev->base_inner + REG_CQ_SUB_THR0_BASEADDR_MSB_1),
			 readl_relaxed(raw_dev->base_inner + REG_CQ_SUB_THR0_DESC_SIZE_1));
		dev_info(raw_dev->dev,
			 "SUB2 outer b/msb/size=%08x/%x/%x  inner=%08x/%x/%x\n",
			 readl_relaxed(raw_dev->base + REG_CQ_SUB_THR0_BASEADDR_2),
			 readl_relaxed(raw_dev->base + REG_CQ_SUB_THR0_BASEADDR_MSB_2),
			 readl_relaxed(raw_dev->base + REG_CQ_SUB_THR0_DESC_SIZE_2),
			 readl_relaxed(raw_dev->base_inner + REG_CQ_SUB_THR0_BASEADDR_2),
			 readl_relaxed(raw_dev->base_inner + REG_CQ_SUB_THR0_BASEADDR_MSB_2),
			 readl_relaxed(raw_dev->base_inner + REG_CQ_SUB_THR0_DESC_SIZE_2));

		dev_info(raw_dev->dev,
			 "CQI_R1 outer b/msb=%08x/%08x inner b/msb=%08x/%08x\n",
			 readl_relaxed(raw_dev->base + REG_CQI_R1_BASE),
			 readl_relaxed(raw_dev->base + REG_CQI_R1_BASE_MSB),
			 readl_relaxed(raw_dev->base_inner + REG_CQI_R1_BASE),
			 readl_relaxed(raw_dev->base_inner + REG_CQI_R1_BASE_MSB));
		dev_info(raw_dev->dev,
			 "CQI_R2 outer b/msb=%08x/%08x inner b/msb=%08x/%08x\n",
			 readl_relaxed(raw_dev->base + REG_CQI_R2_BASE),
			 readl_relaxed(raw_dev->base + REG_CQI_R2_BASE_MSB),
			 readl_relaxed(raw_dev->base_inner + REG_CQI_R2_BASE),
			 readl_relaxed(raw_dev->base_inner + REG_CQI_R2_BASE_MSB));
		dev_info(raw_dev->dev,
			 "CQI_R3 outer b/msb=%08x/%08x inner b/msb=%08x/%08x\n",
			 readl_relaxed(raw_dev->base + REG_CQI_R3_BASE),
			 readl_relaxed(raw_dev->base + REG_CQI_R3_BASE_MSB),
			 readl_relaxed(raw_dev->base_inner + REG_CQI_R3_BASE),
			 readl_relaxed(raw_dev->base_inner + REG_CQI_R3_BASE_MSB));
		dev_info(raw_dev->dev,
			 "CQI_R4 outer b/msb=%08x/%08x inner b/msb=%08x/%08x\n",
			 readl_relaxed(raw_dev->base + REG_CQI_R4_BASE),
			 readl_relaxed(raw_dev->base + REG_CQI_R4_BASE_MSB),
			 readl_relaxed(raw_dev->base_inner + REG_CQI_R4_BASE),
			 readl_relaxed(raw_dev->base_inner + REG_CQI_R4_BASE_MSB));

		/* Full CQ engine block sweep: find the register the SCQ
		 * DB-load fetch actually samples. Everything we wrote in sw
		 * is known, so any value that differs is a live engine
		 * internal pointer.
		 */
		for (i = 0x0; i < 0x400; i += 8) {
			dev_info(raw_dev->dev,
				 "CTLREG o%03x=%08x %08x i%03x=%08x %08x\n",
				 i, readl_relaxed(raw_dev->base + i),
				 readl_relaxed(raw_dev->base + i + 4),
				 i, readl_relaxed(raw_dev->base_inner + i),
				 readl_relaxed(raw_dev->base_inner + i + 4));
		}
		for (i = 0x400; i < 0x800; i += 8) {
			dev_info(raw_dev->dev,
				 "CQREG o%03x=%08x %08x i%03x=%08x %08x\n",
				 i, readl_relaxed(raw_dev->base + i),
				 readl_relaxed(raw_dev->base + i + 4),
				 i, readl_relaxed(raw_dev->base_inner + i),
				 readl_relaxed(raw_dev->base_inner + i + 4));
		}
		for (i = 0x800; i < 0x900; i += 8)
			dev_info(raw_dev->dev,
				 "CQREG o%03x=%08x %08x i%03x=%08x %08x\n",
				 i, readl_relaxed(raw_dev->base + i),
				 readl_relaxed(raw_dev->base + i + 4),
				 i, readl_relaxed(raw_dev->base_inner + i),
				 readl_relaxed(raw_dev->base_inner + i + 4));

		/* CQI (CQ input DMA) engine area: the CQI_R2 port is the one
		 * faulting at iova 0, and 0x4400-0x4600 was never covered by
		 * the earlier sweeps.
		 */
		for (i = 0x4400; i < 0x4600; i += 8)
			dev_info(raw_dev->dev,
				 "CQIREG o%03x=%08x %08x i%03x=%08x %08x\n",
				 i, readl_relaxed(raw_dev->base + i),
				 readl_relaxed(raw_dev->base + i + 4),
				 i, readl_relaxed(raw_dev->base_inner + i),
				 readl_relaxed(raw_dev->base_inner + i + 4));

		/* Vendor appends DCIF descriptors at raw_base+0x40c0 — a
		 * second module page [0x4000..) that our sweeps never
		 * covered. Some SCQ/DB-load address regs may live there.
		 */
		for (i = 0x4000; i < 0x4000; i += 8)
			dev_info(raw_dev->dev,
				 "PG4REG o%03x=%08x %08x i%03x=%08x %08x\n",
				 i, readl_relaxed(raw_dev->base + i),
				 readl_relaxed(raw_dev->base + i + 4),
				 i, readl_relaxed(raw_dev->base_inner + i),
				 readl_relaxed(raw_dev->base_inner + i + 4));
		for (i = 0x4600; i < 0x5000; i += 8)
			dev_info(raw_dev->dev,
				 "PG4REG o%03x=%08x %08x i%03x=%08x %08x\n",
				 i, readl_relaxed(raw_dev->base + i),
				 readl_relaxed(raw_dev->base + i + 4),
				 i, readl_relaxed(raw_dev->base_inner + i),
				 readl_relaxed(raw_dev->base_inner + i + 4));

		/* Dump the desc table actually sitting in DRAM at the THR0
		 * base the engine was given, so a fetch mismatch (engine
		 * reading 0 instead of this) can be pinned to table content.
		 */
		if (rubens_cq_va) {
			int d;

			for (d = 0; d < 0x80 && d < rubens_cq_size; d += 16)
				dev_info(raw_dev->dev,
					 "CQDRAM %04x: %8x %8x %8x %8x\n",
					 d,
					 ((u32 *)rubens_cq_va)[d / 4],
					 ((u32 *)rubens_cq_va)[d / 4 + 1],
					 ((u32 *)rubens_cq_va)[d / 4 + 2],
					 ((u32 *)rubens_cq_va)[d / 4 + 3]);
		}
		break;
	case M4U_PORT_L16_CAM2_RAWI_R2:
	case M4U_PORT_L27_CAM2_RAWI_R2:
	case M4U_PORT_L28_CAM2_RAWI_R2:
		// M4U_PORT CAM2_RAWI_R2
		rawi_inner_addr =
				readl_relaxed(raw_dev->base_inner + REG_RAWI_R2_BASE);
		rawi_inner_addr_msb =
				readl_relaxed(raw_dev->base_inner + REG_RAWI_R2_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->base_inner +
					REG_RAWI_R2_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->base_inner +
					REG_RAWI_R2_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "rawi_r2: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			rawi_inner_addr_msb, rawi_inner_addr, stride, ysize);

		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->base + CAMDMATOP_BASE,
				"RAWI_R2", dbg_RAWI_R2, ARRAY_SIZE(dbg_RAWI_R2));
		break;
	case M4U_PORT_L16_CAM2_RAWI_R3:
	case M4U_PORT_L27_CAM2_RAWI_R3:
	case M4U_PORT_L28_CAM2_RAWI_R3:
		// M4U_PORT CAM2_RAWI_R2
		rawi_inner_addr =
				readl_relaxed(raw_dev->base_inner + REG_RAWI_R3_BASE);
		rawi_inner_addr_msb =
				readl_relaxed(raw_dev->base_inner + REG_RAWI_R3_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->base_inner +
					REG_RAWI_R3_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->base_inner +
					REG_RAWI_R3_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "rawi_r3: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 rawi_inner_addr_msb, rawi_inner_addr, stride, ysize);

		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->base + CAMDMATOP_BASE,
				"RAWI_R3", dbg_RAWI_R3, ARRAY_SIZE(dbg_RAWI_R3));
		break;
	case M4U_PORT_L16_CAM2_RAWI_R5:
	case M4U_PORT_L27_CAM2_RAWI_R5:
	case M4U_PORT_L28_CAM2_RAWI_R5:
		// M4U_PORT CAM2_RAWI_R5
		rawi_inner_addr =
				readl_relaxed(raw_dev->base_inner + REG_RAWI_R5_BASE);
		rawi_inner_addr_msb =
				readl_relaxed(raw_dev->base_inner + REG_RAWI_R5_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->base_inner +
					REG_RAWI_R5_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->base_inner +
					REG_RAWI_R5_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "rawi_r5: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 rawi_inner_addr_msb, rawi_inner_addr, stride, ysize);

		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->base + CAMDMATOP_BASE,
				"RAWI_R5", dbg_RAWI_R5, ARRAY_SIZE(dbg_RAWI_R5));
		break;
	case M4U_PORT_L16_CAM2_AAI_R1:
	case M4U_PORT_L27_CAM2_AAI_R1:
	case M4U_PORT_L28_CAM2_AAI_R1:
		// M4U_PORT CAM2_RAWI_R6
		rawi_inner_addr =
				readl_relaxed(raw_dev->base_inner + REG_RAWI_R6_BASE);
		rawi_inner_addr_msb =
				readl_relaxed(raw_dev->base_inner + REG_RAWI_R6_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->base_inner +
					REG_RAWI_R6_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->base_inner +
					REG_RAWI_R6_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "rawi_r6: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 rawi_inner_addr_msb, rawi_inner_addr, stride, ysize);
		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->base + CAMDMATOP_BASE,
				"RAWI_R6", dbg_RAWI_R6, ARRAY_SIZE(dbg_RAWI_R6));
		break;
	case M4U_PORT_L17_CAM3_YUVO_R1:
	case M4U_PORT_L29_CAM3_YUVO_R1:
	case M4U_PORT_L30_CAM3_YUVO_R1:
		// M4U_PORT CAM3_YUVO_R1 : yuvo_r1 + yuvbo_r1
		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVO_R1_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVO_R1_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVO_R1_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVO_R1_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvo_r1: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVBO_R1_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVBO_R1_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVBO_R1_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVBO_R1_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvbo_r1: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"YUVO_R1", dbg_YUVO_R1, ARRAY_SIZE(dbg_YUVO_R1));
		break;
	case M4U_PORT_L17_CAM3_YUVO_R3:
	case M4U_PORT_L29_CAM3_YUVO_R3:
	case M4U_PORT_L30_CAM3_YUVO_R3:
		// M4U_PORT CAM3_YUVO_R3 : yuvo_r3 + yuvbo_r3
		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVO_R3_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVO_R3_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVO_R3_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVO_R3_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvo_r3: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVBO_R3_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVBO_R3_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVBO_R3_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVBO_R3_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvbo_r3: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"YUVO_R3", dbg_YUVO_R3, ARRAY_SIZE(dbg_YUVO_R3));
		break;
	case M4U_PORT_L17_CAM3_YUVCO_R1:
	case M4U_PORT_L29_CAM3_YUVCO_R1:
	case M4U_PORT_L30_CAM3_YUVCO_R1:
		// M4U_PORT CAM3_YUVCO_R1 : yuvco_r1 + yuvdo_r1 + yuvco_r3 + yuvdo_r3
		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVCO_R1_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVCO_R1_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVCO_R1_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVCO_R1_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvco_r1: inner_addr_msb:0x%x, inner_addr:%08x\n, stride:0x%x, ysize:0x%x",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVDO_R1_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVDO_R1_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVDO_R1_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVDO_R1_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvdo_r1: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVCO_R3_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVCO_R3_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVCO_R3_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVCO_R3_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvco_r3: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVDO_R3_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVDO_R3_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVDO_R3_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVDO_R3_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvdo_r3: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"YUVCO_R1", dbg_YUVCO_R1, ARRAY_SIZE(dbg_YUVCO_R1));
		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"YUVCO_R3", dbg_YUVCO_R3, ARRAY_SIZE(dbg_YUVCO_R3));
		break;
	case M4U_PORT_L17_CAM3_YUVO_R2:
	case M4U_PORT_L29_CAM3_YUVO_R2:
	case M4U_PORT_L30_CAM3_YUVO_R2:
		// M4U_PORT CAM3_YUVO_R2 : yuvo_r2 + yuvbo_r2 + yuvo_r4 + yuvbo_r4
		//                           + yuvo_r5 + yuvbo_r5
		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVO_R2_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVO_R2_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVO_R2_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVO_R2_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvo_r2: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVBO_R2_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVBO_R2_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVBO_R2_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVBO_R2_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvbo_r2: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVO_R4_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVO_R4_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVO_R4_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVO_R4_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvo_r4: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVBO_R4_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVBO_R4_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVBO_R4_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVBO_R4_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvbo_r4: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVO_R5_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVO_R5_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVO_R5_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVO_R5_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvo_r5: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVBO_R5_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_YUVBO_R5_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVBO_R5_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_YUVBO_R5_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "yuvbo_r5: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"YUVO_R2", dbg_YUVO_R2, ARRAY_SIZE(dbg_YUVO_R2));
		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"YUVO_R4", dbg_YUVO_R4, ARRAY_SIZE(dbg_YUVO_R4));
		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"YUVO_R5", dbg_YUVO_R5, ARRAY_SIZE(dbg_YUVO_R5));
		break;
	case M4U_PORT_L17_CAM3_RZH1N2TO_R1:
	case M4U_PORT_L29_CAM3_RZH1N2TO_R1:
	case M4U_PORT_L30_CAM3_RZH1N2TO_R1:
		// M4U_PORT CAM3_RZH1N2TO_R1 : rzh1n2to_r1 + rzh1n2tbo_r1 + rzh1n2to_r2
		//                               + rzh1n2to_r3 + rzh1n2tbo_r3
		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_RZH1N2TO_R1_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_RZH1N2TO_R1_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_RZH1N2TO_R1_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_RZH1N2TO_R1_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "rzh1n2to_r1: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_RZH1N2TBO_R1_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_RZH1N2TBO_R1_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_RZH1N2TBO_R1_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_RZH1N2TBO_R1_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "rzh1n2tbo_r1: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_RZH1N2TO_R2_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_RZH1N2TO_R2_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_RZH1N2TO_R2_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_RZH1N2TO_R2_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "rzh1n2to_r2: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_RZH1N2TO_R3_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_RZH1N2TO_R3_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_RZH1N2TO_R3_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_RZH1N2TO_R3_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "rzh1n2to_r3: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_RZH1N2TBO_R3_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_RZH1N2TBO_R3_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_RZH1N2TBO_R3_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_RZH1N2TBO_R3_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "rzh1n2tbo_r3: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"RZH1N2TO_R1", dbg_RZH1N2TO_R1, ARRAY_SIZE(dbg_RZH1N2TO_R1));
		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"RZH1N2TO_R2", dbg_RZH1N2TO_R2, ARRAY_SIZE(dbg_RZH1N2TO_R2));
		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"RZH1N2TO_R3", dbg_RZH1N2TO_R3, ARRAY_SIZE(dbg_RZH1N2TO_R3));
		break;
	case M4U_PORT_L17_CAM3_DRZS4NO_R1:
	case M4U_PORT_L29_CAM3_DRZS4NO_R1:
	case M4U_PORT_L30_CAM3_DRZS4NO_R1:
		// M4U_PORT CAM3_DRZS4NO_R1 : drzs4no_r1 + drzs4no_r2 + drzs4no_r3
		//                               + lmvo_r1 + actso_r1
		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_DRZS4NO_R1_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_DRZS4NO_R1_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_DRZS4NO_R1_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_DRZS4NO_R1_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "drzs4no_r1: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_DRZS4NO_R2_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_DRZS4NO_R2_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_DRZS4NO_R2_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_DRZS4NO_R2_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "drzs4no_r2: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_DRZS4NO_R3_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_DRZS4NO_R3_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_DRZS4NO_R3_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_DRZS4NO_R3_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "drzs4no_r3: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_ACTSO_R1_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_ACTSO_R1_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_ACTSO_R1_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_ACTSO_R1_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "actso_r1: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"DRZS4NO_R1", dbg_DRZS4NO_R1, ARRAY_SIZE(dbg_DRZS4NO_R1));
		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"DRZS4NO_R2", dbg_DRZS4NO_R2, ARRAY_SIZE(dbg_DRZS4NO_R2));
		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"DRZS4NO_R3", dbg_DRZS4NO_R3, ARRAY_SIZE(dbg_DRZS4NO_R3));
		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"ACTSO_R1", dbg_ACTSO_R1, ARRAY_SIZE(dbg_ACTSO_R1));
		break;
	case M4U_PORT_L17_CAM3_TNCSO_R1:
	case M4U_PORT_L29_CAM3_TNCSO_R1:
	case M4U_PORT_L30_CAM3_TNCSO_R1:
		// M4U_PORT CAM3_TNCSO_R1 : tncso_r1 + tncsbo_r1 + tncsho_r1 + tncsyo_r1
		inner_addr =
				readl_relaxed(raw_dev->yuv_base_inner + REG_TNCSYO_R1_BASE);
		inner_addr_msb =
				readl_relaxed(raw_dev->yuv_base_inner + REG_TNCSYO_R1_BASE_MSB);
		stride =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_TNCSYO_R1_BASE + REG_STRDIE_OFFSET);
		ysize =
				readl_relaxed(raw_dev->yuv_base_inner +
					REG_TNCSYO_R1_BASE + REG_YSIZE_OFFSET);
		dev_info(raw_dev->dev,
			 "tncsyo_r1: inner_addr_msb:0x%x, inner_addr:%08x, stride:0x%x, ysize:0x%x\n",
			 inner_addr_msb, inner_addr, stride, ysize);

		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"TNCSO_R1", dbg_TNCSO_R1, ARRAY_SIZE(dbg_TNCSO_R1));
		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"TNCSBO_R1", dbg_TNCSBO_R1, ARRAY_SIZE(dbg_TNCSBO_R1));
		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"TNCSHO_R1", dbg_TNCSHO_R1, ARRAY_SIZE(dbg_TNCSHO_R1));
		mtk_cam_dump_dma_debug(raw_dev->dev, raw_dev->yuv_base + CAMDMATOP_BASE,
				"TNCSYO_R1", dbg_TNCSYO_R1, ARRAY_SIZE(dbg_TNCSYO_R1));
		break;
	default:
		break;
	}
	dev_info(dev, "=================== [CAMSYS M4U] Dump End ====================\n");
	if (s_data)
		mtk_cam_req_dump(s_data, MTK_CAM_REQ_DUMP_DEQUEUE_FAILED, "M4U TF", false);
	else
		dev_info(raw_dev->dev, "s_data is null\n");

	return 0;
}
#endif

static const struct dev_pm_ops mtk_yuv_pm_ops = {
	SET_RUNTIME_PM_OPS(mtk_yuv_runtime_suspend, mtk_yuv_runtime_resume,
			   NULL)
};

static const struct of_device_id mtk_yuv_of_ids[] = {
	{.compatible = "mediatek,cam-yuv",},
	{}
};
MODULE_DEVICE_TABLE(of, mtk_yuv_of_ids);

struct platform_driver mtk_cam_yuv_driver = {
	.probe   = mtk_yuv_probe,
	.remove  = mtk_yuv_remove,
	.driver  = {
		.name  = "mtk-cam yuv",
		.of_match_table = of_match_ptr(mtk_yuv_of_ids),
		.pm     = &mtk_yuv_pm_ops,
	}
};
