// SPDX-License-Identifier: GPL-2.0
/*
 * p3s DisplayPort bring-up probe on Exynos 2100: DPCD and EDID over AUX
 * (stage A), link training and the controller's BIST picture (stage B).
 *
 * Out-of-tree bring-up tool, not a driver. Every step is a separate debugfs
 * command so it can be run and observed on its own.
 *
 * Register offsets and sequences adapted from:
 *  - t2s_dp_probe.c, jimmycarles9991-glitch/t2s-mainline-linux (GPL-2.0)
 *  - Samsung dpu30 cal_2100/displayport_reg.c (GPL-2.0),
 *    Copyright (c) 2016 Samsung Electronics Co., Ltd.
 *
 * The PHY and combo windows are owned by phy-exynos5-usbdrd, so they are
 * mapped with plain ioremap() (no request_mem_region), as t2s does.
 *
 * Usage: echo <cmd> > /sys/kernel/debug/p3s_dp/cmd
 *   recon   read PMU isolation and CMU_HSI0 gate words (read only)
 *   clk     enable the four combo PHY clocks from the PHY DT node
 *   gates   force the DP_LINK clock gates on (CMU_HSI0)
 *   link    read the DP link SYSTEM registers (read only, needs gates)
 *   iso     release the USBDP PHY isolation (PMU 0x730)
 *   apb     take the PMA APB interface out of reset
 *   canary  read a few PMA registers (read only, needs apb)
 *   phy     AUX and lane setup, release PMA resets, DP PHY resets
 *   aux     DP link software reset and PCS/AUX function enables
 *   gpio    enable the SBU/AUX switch, set its select to sbu_sel
 *   dpcd    read DPCD 0x000-0x00f
 *   sweep   try all four sbu_sel/pn_inv combinations on DPCD_REV
 *   edid    read EDID over I2C-over-AUX
 *   dpcdrd <addr> <len>  read up to 16 DPCD bytes (hex arguments)
 *   train   link training (module params rate, lanes, sw_sel, ssc)
 *   bist [1080|720|480] [type]  video timing, M/N and BIST pattern
 *   bistoff stop the video stream
 *   recon2  read DPU owner maps, panel window/channel, DECON2 (read only)
 *   decon bg [rrggbb] [khz]             DECON2 background colour on DP
 *   decon fb [win] [ch] [fmt] [khz]     1440x1080 crop of the splash on DP
 *   decon fbat <base> <w> <h> <stride_px> [win ch fmt khz]
 *                                       scan out any physical buffer
 *   decon ram [w h]                     test pattern in allocated RAM
 *   decon flip <base>                   change the running buffer address
 *   decon stat                          fps, frame count, error bits
 *                                       (clears the latched ones)
 *   decon off                           stop DECON2, undo the decon writes
 *   restore stop DECON2 and video, power the sink down, undo every change, newest first
 */
#define DEBUG
#define pr_fmt(fmt) "p3s_dp: " fmt

#include <linux/bitfield.h>
#include <linux/clk.h>
#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/dma-map-ops.h>
#include <linux/dma-mapping.h>
#include <linux/gpio/consumer.h>
#include <linux/gpio/machine.h>
#include <linux/i2c.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/ktime.h>
#include <linux/math64.h>
#include <linux/minmax.h>
#include <linux/mm.h>
#include <linux/string.h>
#include <linux/mfd/syscon.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/of.h>
#include <linux/of_clk.h>
#include <linux/platform_device.h>
#include <linux/regmap.h>
#include <linux/seq_file.h>
#include <linux/uaccess.h>
#include <linux/usb/role.h>
#include <linux/usb/typec.h>
#include <linux/workqueue.h>

#include "p3s_dp.h"

static int orient;
module_param(orient, int, 0644);
MODULE_PARM_DESC(orient, "Type-C orientation from max77705 state: 1 normal, 2 reverse");

static char *pins = "C";
module_param(pins, charp, 0444);
MODULE_PARM_DESC(pins, "DP pin assignment: C (4 lanes) or D (2 lanes)");

static int sbu_sel;
module_param(sbu_sel, int, 0644);
MODULE_PARM_DESC(sbu_sel, "SBU switch select level (gpp12-0)");

static int pn_inv;
module_param(pn_inv, int, 0644);
MODULE_PARM_DESC(pn_inv, "AUX P/N inversion in the DP controller");

static bool wlog = true;
module_param(wlog, bool, 0644);
MODULE_PARM_DESC(wlog, "log every register write (address, old, new)");

static int rate;
module_param(rate, int, 0644);
MODULE_PARM_DESC(rate, "DPCD link rate code, 0x06 or 0x0a (0: HBR, then RBR)");

static int lanes = 4;
module_param(lanes, int, 0644);
MODULE_PARM_DESC(lanes, "main link lane count: 1, 2 or 4");

static int sw_sel = -1;
module_param(sw_sel, int, 0644);
MODULE_PARM_DESC(sw_sel, "vendor dp_sw_sel for lane mapping: -1 = !usb_dir, else 0 or 1");

static bool ssc;
module_param(ssc, bool, 0644);
MODULE_PARM_DESC(ssc, "0.5% down-spread (vendor leaves it off)");

static bool force;
module_param(force, bool, 0644);
MODULE_PARM_DESC(force, "decon: ignore the DECON0 window/channel owner gate");

static bool lh;
module_param(lh, bool, 0644);

static bool ropll = true;
module_param(ropll, bool, 0644);
MODULE_PARM_DESC(ropll, "set CMN0051 ROPLL_EN (t2s does; pixel clock for DECON2)");

static int vid_late = 1;
module_param(vid_late, int, 0644);
MODULE_PARM_DESC(vid_late, "decon start: 0 SST1 stream on before DECON2 setup, 1 (default) LH before DECON2 enable and stream after RUN, 2 all after RUN, 3 stream before DECON2 setup and LH just before DECON2 enable (vendor). Underflows measured: 1 with stop_mode 0 9/16 and 7/10, with stop_mode 1 0/16; 3 with stop_mode 0 11/16, with stop_mode 1 16/16");

static int stop_mode = 1;
module_param(stop_mode, int, 0644);
MODULE_PARM_DESC(stop_mode, "decon stop: 0 DECON2 instant off, 1 (default) vendor order: per-frame off, LH off, video off, DECON2 reset, MST stream enable stays set. Underflows measured with vid_late 1: 0: 9/16 and 7/10, 1: 0/16");

static int start_retries = 2;
module_param(start_retries, int, 0644);
MODULE_PARM_DESC(start_retries, "decon start: stop and start again while the FIFO underflow persists, 0-2 times (0: only log it)");

static int skip;
module_param(skip, int, 0644);
MODULE_PARM_DESC(skip, "debug: decon start skips 1=DPIF_SEL 2=SST1 stream 4=DECON2 init+enable");
MODULE_PARM_DESC(lh, "bist: also set SST1_LH_PWR_ON (vendor does this from DECON)");

/* physical windows */
#define DP_LINK_BASE		0x10ab0000
#define DP_LINK_SIZE		0x6da8
#define PHY_PMA_BASE		0x10ae0000
#define PHY_PMA_SIZE		0x2800
#define COMBO_BASE		0x10c00000
#define COMBO_SIZE		0x200
#define CMU_HSI0_BASE		0x10a00000
#define CMU_HSI0_SIZE		0x4000

#define PMU_PHY_USB20		0x72c
#define PMU_PHY_USBDP		0x730

/* CMU_HSI0 (vendor cmucal-sfr.c) */
#define CMU_GAT_DP_GTC		0x2004
#define CMU_GAT_DP_PCLK		0x2008
#define  GAT_MANUAL		BIT(20)
#define  GAT_CG_VAL		BIT(21)
#define  GAT_AUTO		BIT(28)
#define CMU_QCH_DP_GTC		0x3014
#define CMU_QCH_DP_PCLK		0x3018
#define  QCH_ENABLE		BIT(0)
#define  QCH_CLOCK_REQ		BIT(1)

/* combo (DRD link) block; only SECPMACTL is written */
#define SECPMACTL		0x48
#define  PMA_APB_SW_RST		BIT(0)
#define  PMA_INIT_SW_RST	BIT(1)
#define  PMA_CMN_SW_RST		BIT(2)
#define  PMA_TRSV_SW_RST	BIT(3)
#define  PMA_LOW_PWR		BIT(4)
#define  PMA_REF_FREQ_SEL	GENMASK(9, 8)
#define  PMA_LCPLL_REF_SEL	GENMASK(11, 10)
#define  PMA_ROPLL_REF_SEL	GENMASK(13, 12)

/* PMA */
#define CMN_REG0008		0x0020
#define CMN_REG000A		0x0028
#define CMN_REG005E		0x0178
#define CMN_REG00AC		0x02b0
#define CMN_REG00B1		0x02c4
#define CMN_REG00B8		0x02e0
#define CMN_REG00B9		0x02e4
#define CMN_REG00BD		0x02f4
#define CMN_REG0105		0x0414
#define CMN_REG0189		0x0624
#define CMN_REG0194		0x0650
#define CMN_REG01C0		0x0700
#define TRSV_REG0413		0x104c
#define TRSV_REG0813		0x204c
#define  SSC_EN			BIT(5)		/* in CMN_REG00B8 */
#define  DP_TX_LINK_BW		GENMASK(5, 4)	/* in CMN_REG00B9 */

/* DP link */
#define SYS_VERSION		0x0000
#define SYS_SW_RESET		0x0004
#define SYS_CLK_CONTROL		0x0008
#define  CLK_TXCLK_SEL		BIT(5)
#define SYS_SW_FUNC_EN		0x0014
#define SYS_COMMON_FUNC_EN	0x0018
#define  AUX_FUNC_EN		BIT(0)
#define  PCS_FUNC_EN		BIT(1)
#define SYS_HPD_CONTROL		0x0028
#define SYS_PLL_LOCK		0x002c
#define AUX_CONTROL		0x1000
#define  AUX_PN_INV		BIT(1)
#define  AUX_TOUT_MODE		(0x3 << 12)
#define AUX_TRAN_START		0x1004
#define AUX_BUF_CLEAR		0x1008
#define AUX_ADDR_ONLY		0x100c
#define AUX_REQ_CONTROL		0x1010
#define AUX_CMD_CONTROL		0x1014
#define  AUX_DEFER_EN		BIT(8)
#define AUX_MONITOR_1		0x1018
#define  AUX_CMD_STATUS		(0xf << 8)
#define AUX_MONITOR_2		0x101c
#define AUX_TX_DATA0		0x1030
#define AUX_RX_DATA0		0x1040

#define AUX_I2C_WRITE		0x4
#define AUX_I2C_READ		0x5
#define AUX_DPCD_WRITE		0x8
#define AUX_DPCD_READ		0x9

/* DP link: main link, PCS and SST1 (vendor regs-displayport.h) */
#define SYS_LANE_COUNT		0x0010
#define SYS_SW_FUNC_SST1	0x001c
#define  SST_VIDEO_FUNC_EN	BIT(0)
#define  SST_LH_PWR_ON		BIT(4)
#define  SST_LH_PWR_ON_STATUS	BIT(5)
#define  CLK_TXCLK_SEL_MODE	BIT(4)
#define MST_STREAM_1_ENABLE	0x2010
#define PCS_CONTROL		0x3000
#define  PCS_TRAIN_PATTERN	GENMASK(6, 4)
#define  SCRAMBLE_BYPASS	BIT(0)
#define PCS_LANE_CONTROL	0x3004
#define PCS_TEST_PATTERN	0x3008
#define SST1_MAIN_CONTROL	0x5000
#define  MVID_MODE		BIT(11)
#define  VIDEO_MODE		BIT(6)
#define  ENHANCED_MODE		BIT(5)
#define SST1_MVID_MASTER	0x5044
#define SST1_NVID_MASTER	0x5048
#define SST1_MVID_SFR		0x504c
#define SST1_NVID_SFR		0x5050
#define SST1_MVID_MON		0x5054
#define SST1_TU_INT_OFF		0x5080
#define SST1_TU_FRAC_OFF	0x5084
#define SST1_TU_THR_OFF		0x5088
#define SST1_TU_THR_SEL_OFF	0x508c
#define SST1_TU_INT_ON		0x5090
#define SST1_TU_FRAC_ON		0x5094
#define SST1_TU_THR_ON		0x5098
#define SST1_TU_THR_SEL_ON	0x509c
#define SST1_TU_MODE		0x5104
#define SST1_VIDEO_CONTROL	0x5400
#define  STRM_VALID_FORCE	BIT(9)
#define  STRM_VALID_CTRL	BIT(8)
#define  DYNAMIC_RANGE		BIT(7)
#define  VIDEO_BPC		GENMASK(6, 4)
#define  COLOR_FORMAT		GENMASK(3, 2)
#define  VSYNC_POL		BIT(1)
#define  HSYNC_POL		BIT(0)
#define SST1_VIDEO_ENABLE	0x5404
#define SST1_MASTER_TIMING	0x5408
#define SST1_H_TOTAL		0x5414
#define SST1_V_TOTAL		0x5418
#define SST1_H_FP		0x541c
#define SST1_H_BP		0x5420
#define SST1_H_ACTIVE		0x5424
#define SST1_V_FP		0x5428
#define SST1_V_BP		0x542c
#define SST1_V_ACTIVE		0x5430
#define SST1_BIST_CONTROL	0x5450
#define  CTS_BIST_EN		BIT(17)
#define  BIST_USER_DATA_EN	BIT(4)
#define  BIST_EN		BIT(3)
#define  BIST_TYPE		GENMASK(1, 0)
#define SST1_DEBUG_FSM		0x5460
#define SST1_DEBUG_MAPI		0x5464

enum { DONE_CLK, DONE_GATES, DONE_LINK, DONE_ISO, DONE_APB, DONE_CANARY,
       DONE_PHY, DONE_AUX, DONE_GPIO, DONE_TRAIN, DONE_BIST,
       DONE_STREAM, DONE_DECON };

static const char * const phy_clk_names[] = {
	"phy", "ctrl_aclk", "ctrl_pclk", "scl_pclk",
};

struct undo {
	void __iomem *addr;	/* NULL: PMU register */
	u32 phys;
	u32 old;
	u32 mask;
};

static struct {
	void __iomem *link, *pma, *combo, *cmu;
	struct regmap *pmu;
	struct device_node *phy_np;
	struct clk *clks[ARRAY_SIZE(phy_clk_names)];
	struct platform_device *pdev;
	struct gpio_desc *aux_oe, *sbu, *usb_dir;
	bool gpio_driven;
	unsigned long done;
	struct undo undo[384];
	int decon_mark;		/* dp.nundo before the decon writes */
	int dch, dwin;		/* DPP channel and window in use, -1: none */
	u32 dsrc;		/* SRC_SIZE of the running plane */
	u32 dh, dw;		/* its image size */
	struct page *ram;	/* decon ram buffer, NULL: none */
	dma_addr_t ram_dma;
	size_t ram_size;
	u32 stat_frames;	/* fps baseline */
	u64 stat_ns;
	int nundo;
	struct mutex lock;
	struct dentry *dir;
	u8 dpcd[16];
	bool dpcd_ok;
	u8 edid[512];
	struct debugfs_blob_wrapper edid_blob;
	bool txclk;		/* link system clock switched to TXCLK */
	bool sink_touched;	/* train wrote to the sink's DPCD */
	u8 link_rate, link_lanes, sink_lanes_b2;
	u8 lane_st[3];		/* DPCD 0x202-0x204 */
	int bist_mode;
	int phy_orient;		/* orient the PHY was set up for */
	bool audio_on;		/* SST1 audio programmed by p3s_dpaudio */
	void (*audio_lost)(void);
} dp;

/* audio_on, for the atomic trigger; all other audio state is under dp.lock */
static DEFINE_SPINLOCK(audio_trig_lock);

static bool done(int bit)
{
	return test_bit(bit, &dp.done);
}

/* Read with the address logged first: a hung access then names itself. */
static u32 rd_announce(const char *what, void __iomem *base, u32 phys, u32 off)
{
	u32 v;

	pr_info("R %08x (%s) ...\n", phys + off, what);
	v = readl(base + off);
	pr_info("R %08x (%s) = %08x\n", phys + off, what, v);
	return v;
}

/* Write without undo: self-clearing strobes and AUX data. */
static void wr_raw(void __iomem *base, u32 phys, u32 off, u32 mask, u32 val)
{
	u32 old = readl(base + off);
	u32 new = (old & ~mask) | (val & mask);

	if (wlog)
		pr_debug("W %08x: %08x -> %08x\n", phys + off, old, new);
	writel(new, base + off);
}

/* Read-modify-write that remembers the old bits for restore. */
static int wr(void __iomem *base, u32 phys, u32 off, u32 mask, u32 val)
{
	u32 old = readl(base + off);

	if (dp.nundo >= ARRAY_SIZE(dp.undo))
		return -ENOSPC;
	dp.undo[dp.nundo++] = (struct undo){ base + off, phys + off, old, mask };
	wr_raw(base, phys, off, mask, val);
	return 0;
}

/*
 * For registers rewritten many times (training): keep only the first old value
 * of each bit, so retries cannot fill the undo table.
 */
static int wr1(void __iomem *base, u32 phys, u32 off, u32 mask, u32 val)
{
	u32 seen = 0;
	int i;

	for (i = 0; i < dp.nundo; i++)
		if (dp.undo[i].addr == base + off)
			seen |= dp.undo[i].mask;
	if (mask & ~seen)
		return wr(base, phys, off, mask, val);
	wr_raw(base, phys, off, mask, val);
	return 0;
}

#define set_link(off, m, v)	wr1(dp.link, DP_LINK_BASE, off, m, v)
#define set_pma(off, m, v)	wr1(dp.pma, PHY_PMA_BASE, off, m, v)

#define wr_link(off, m, v)	wr(dp.link, DP_LINK_BASE, off, m, v)
#define wr_pma(off, m, v)	wr(dp.pma, PHY_PMA_BASE, off, m, v)
#define wr_combo(off, m, v)	wr(dp.combo, COMBO_BASE, off, m, v)
#define wr_cmu(off, m, v)	wr(dp.cmu, CMU_HSI0_BASE, off, m, v)
#define raw_link(off, m, v)	wr_raw(dp.link, DP_LINK_BASE, off, m, v)

static int pmu_read(u32 off, u32 *val)
{
	int ret = regmap_read(dp.pmu, off, val);

	pr_info("PMU %03x = %08x (ret %d)\n", off, ret ? 0 : *val, ret);
	return ret;
}

/* The PMA must not be touched while isolated: the access hangs or SErrors. */
static int pma_accessible(void)
{
	u32 v = 0;
	int ret;

	if (!done(DONE_CLK) || !done(DONE_APB))
		return -EPERM;
	ret = regmap_read(dp.pmu, PMU_PHY_USBDP, &v);
	if (ret)
		return ret;
	return (v & BIT(0)) ? 0 : -EPERM;
}

/*
 * SST1 audio for p3s_dpaudio.ko: 48 kHz, 2 channels, 16 bit, samples pushed
 * into the FIFO by a PL330. Sequence of the vendor displayport_reg.c
 * (cal_2100), as in pulpoff's s10e_dp_audio.c. Nothing here runs unless that
 * module calls p3s_dp_audio_prepare().
 */
#define SST1_AUDIO_FUNC_EN	BIT(1)	/* in SYS_SW_FUNC_SST1 */
#define SST1_AUDIO_FIFO_EN	BIT(2)
#define SST1_MAIN_FIFO_CONTROL	0x5004
#define  CLEAR_AUDIO_FIFO	BIT(3)
#define  MAUD_MODE		BIT(10)	/* in SST1_MAIN_CONTROL */
#define SST1_MAUD_MASTER	0x505c
#define SST1_NAUD_MASTER	0x5060
#define SST1_MAUD_SFR		0x5064
#define SST1_NAUD_SFR		0x5068
#define SST1_AUDIO_CONTROL	0x5800
#define  A_DMA_REQ_GEN_EN	BIT(30)
#define  A_DMA_BURST_SEL	GENMASK(20, 18)
#define  A_BIT_MAPPING		GENMASK(17, 16)
#define  A_PCM_SIZE		GENMASK(14, 13)
#define  A_CH_STATUS_SAME	BIT(5)
#define SST1_AUDIO_ENABLE	0x5804
#define SST1_AUDIO_TIMING_GEN	0x5808
#define SST1_AUDIO_BIST_CONTROL	0x5830
#define  A_SIN_AMPL		GENMASK(7, 4)
#define  A_BIST_EN		BIT(0)
#define SST1_AUDIO_BIST_CHST0	0x5834
#define SST1_AUDIO_BIST_CHST1	0x5838
#define SST1_AUDIO_BUF_CONTROL	0x583c
#define  A_CH_COUNT		GENMASK(16, 12)
#define SST1_AUDIO_REMAP_1_4	0x5840
#define SST1_AUDIO_REMAP_5_8	0x5844
#define SST1_AUDIO_CHST0	0x5860
#define SST1_AUDIO_CHST1	0x5864
/* IEC 60958 channel status */
#define  CS_CLK_ACCUR		GENMASK(29, 28)
#define  CS_FS_FREQ		GENMASK(27, 24)
#define  CS_CH_NUM		GENMASK(23, 20)
#define  CS_SOURCE_NUM		GENMASK(19, 16)
#define  CS_WORD		GENMASK(3, 0)
#define SST1_INFOFRAME_UPDATE	0x5c04
#define SST1_INFOFRAME_SEND	0x5c08
#define  A_INFO			BIT(3)
#define SST1_INFOFRAME_AUDIO0	0x5c50
#define SST1_INFOFRAME_AUDIO1	0x5c54
#define SST1_INFOFRAME_AUDIO2	0x5c58

static void audio_report(void)
{
	static const u32 regs[] = {
		SYS_SW_FUNC_SST1, SST1_AUDIO_CONTROL, SST1_AUDIO_ENABLE,
		SST1_AUDIO_TIMING_GEN, SST1_AUDIO_BUF_CONTROL,
		SST1_INFOFRAME_SEND,
	};
	int i;

	for (i = 0; i < ARRAY_SIZE(regs); i++)
		pr_info("audio: %04x = %08x\n", regs[i],
			readl(dp.link + regs[i]));
}

/* The reverse of audio_start(); undo entries stay for restore. */
static void audio_quiet(void)
{
	unsigned long flags;

	if (!dp.audio_on)
		return;
	audio_report();
	spin_lock_irqsave(&audio_trig_lock, flags);
	dp.audio_on = false;
	raw_link(SST1_AUDIO_TIMING_GEN, BIT(0), 0);
	raw_link(SST1_AUDIO_CONTROL, A_DMA_REQ_GEN_EN, 0);
	spin_unlock_irqrestore(&audio_trig_lock, flags);
	raw_link(SST1_AUDIO_BIST_CONTROL, A_BIST_EN, 0);
	usleep_range(1000, 2000);
	raw_link(SST1_AUDIO_ENABLE, BIT(0), 0);
	raw_link(SYS_SW_FUNC_SST1, SST1_AUDIO_FIFO_EN, 0);
	raw_link(SST1_MAIN_FIFO_CONTROL, CLEAR_AUDIO_FIFO, CLEAR_AUDIO_FIFO);
	raw_link(SST1_INFOFRAME_UPDATE, A_INFO, 0);
	raw_link(SST1_INFOFRAME_SEND, A_INFO, 0);
	pr_info("audio stopped\n");
}

/* The video stream is going away under a user of the audio. */
static void audio_kill(void)
{
	if (!dp.audio_on)
		return;
	audio_quiet();
	if (dp.audio_lost)
		dp.audio_lost();
}

static int audio_start(bool sine)
{
	/* vendor audio_async_m_n, 48 kHz: 1.62 and 2.7 Gbps */
	bool hbr = dp.link_rate == 0x0a;
	u32 ls_khz = hbr ? 270000 : 162000;
	/* 48 kHz, 2 channels, clock not matched to the link */
	u32 cs0 = FIELD_PREP(CS_CLK_ACCUR, 3) | FIELD_PREP(CS_FS_FREQ, 2) |
		  FIELD_PREP(CS_CH_NUM, 2) | FIELD_PREP(CS_SOURCE_NUM, 2);
	u32 cs0m = CS_CLK_ACCUR | CS_FS_FREQ | CS_CH_NUM | CS_SOURCE_NUM;
	unsigned long flags;
	int ret = 0;

	ret |= set_link(SST1_MAIN_CONTROL, MAUD_MODE, 0);
	ret |= set_link(SST1_MAUD_SFR, ~0u, hbr ? 2983 : 4971);
	ret |= set_link(SST1_NAUD_SFR, ~0u, 32768);
	ret |= set_link(SYS_SW_FUNC_SST1, SST1_AUDIO_FUNC_EN, SST1_AUDIO_FUNC_EN);
	/* burst of one word, 16 bit, two samples packed into each word */
	ret |= set_link(SST1_AUDIO_CONTROL,
			A_DMA_REQ_GEN_EN | A_DMA_BURST_SEL | A_PCM_SIZE |
			A_BIT_MAPPING, FIELD_PREP(A_BIT_MAPPING, 2));
	ret |= set_link(SST1_AUDIO_BUF_CONTROL, A_CH_COUNT,
			FIELD_PREP(A_CH_COUNT, 1));
	ret |= set_link(SST1_MAIN_FIFO_CONTROL, CLEAR_AUDIO_FIFO, 0);
	ret |= set_link(SYS_SW_FUNC_SST1, SST1_AUDIO_FIFO_EN, SST1_AUDIO_FIFO_EN);
	ret |= set_link(SST1_MAUD_MASTER, ~0u, 48000);
	ret |= set_link(SST1_NAUD_MASTER, ~0u, ls_khz * 500);
	ret |= set_link(SST1_AUDIO_REMAP_1_4, ~0u, 0x03040201);
	ret |= set_link(SST1_AUDIO_REMAP_5_8, ~0u, 0x08070605);
	ret |= set_link(SST1_AUDIO_ENABLE, BIT(0), BIT(0));
	ret |= set_link(SST1_AUDIO_BIST_CONTROL, A_SIN_AMPL | A_BIST_EN,
			sine ? A_SIN_AMPL | A_BIST_EN : 0);
	ret |= set_link(SST1_AUDIO_BIST_CHST0, cs0m, cs0);
	ret |= set_link(SST1_AUDIO_CHST0, cs0m, cs0);
	ret |= set_link(SST1_AUDIO_BIST_CHST1, CS_WORD, 2);	/* 16 bit */
	ret |= set_link(SST1_AUDIO_CHST1, CS_WORD, 2);
	ret |= set_link(SST1_AUDIO_CONTROL, A_CH_STATUS_SAME, A_CH_STATUS_SAME);
	ret |= set_link(SST1_AUDIO_TIMING_GEN, BIT(0), sine);
	/* audio InfoFrame: PB1 = channels - 1, PB4 = 0: FL/FR */
	ret |= set_link(SST1_INFOFRAME_AUDIO0, ~0u, 1);
	ret |= set_link(SST1_INFOFRAME_AUDIO1, ~0u, 0);
	ret |= set_link(SST1_INFOFRAME_AUDIO2, ~0u, 0);
	ret |= set_link(SST1_INFOFRAME_UPDATE, A_INFO, A_INFO);
	ret |= set_link(SST1_INFOFRAME_SEND, A_INFO, A_INFO);

	spin_lock_irqsave(&audio_trig_lock, flags);
	dp.audio_on = true;
	spin_unlock_irqrestore(&audio_trig_lock, flags);
	if (ret) {
		audio_quiet();
		return -ENOSPC;
	}
	pr_info("audio: 48000 Hz 2ch 16 bit, link %u kHz%s\n", ls_khz,
		sine ? ", test sine" : "");
	audio_report();
	return 0;
}

static void video_stop(void)
{
	audio_kill();
	if (!done(DONE_BIST))
		return;
	/* vendor displayport_reg_stop(), displayport_reg_set_video_bist_mode(0) */
	raw_link(SST1_VIDEO_ENABLE, BIT(0), 0);
	msleep(20);
	raw_link(SST1_VIDEO_CONTROL, STRM_VALID_FORCE | STRM_VALID_CTRL, 0);
	raw_link(SST1_BIST_CONTROL, BIST_EN, 0);
	raw_link(MST_STREAM_1_ENABLE, BIT(0), 0);
	clear_bit(DONE_BIST, &dp.done);
	dp.bist_mode = 0;
	pr_info("video stopped\n");
}

/*
 * Stop video and put the link core back on the oscillator. Must run before the
 * PHY is reset: TXCLK comes from the PHY PLL.
 */
static void link_down(void)
{
	video_stop();
	if (dp.txclk) {
		raw_link(SYS_CLK_CONTROL, CLK_TXCLK_SEL, 0);
		udelay(2);
		dp.txclk = false;
	}
	clear_bit(DONE_TRAIN, &dp.done);
}

static bool decon_busy(void)
{
	if (!done(DONE_DECON) && !done(DONE_STREAM))
		return false;
	pr_err("DECON2 is up: run decon off first\n");
	return true;
}

static int cmd_recon(void)
{
	static const u32 cmu_regs[] = {
		CMU_GAT_DP_GTC, CMU_GAT_DP_PCLK, CMU_QCH_DP_GTC,
		CMU_QCH_DP_PCLK, 0x2038, 0x203c, 0x2050, 0x2054,
	};
	u32 v;
	int i;

	pmu_read(PMU_PHY_USB20, &v);
	pmu_read(PMU_PHY_USBDP, &v);
	for (i = 0; i < ARRAY_SIZE(cmu_regs); i++)
		rd_announce("cmu_hsi0", dp.cmu, CMU_HSI0_BASE, cmu_regs[i]);
	pr_info("gpio aux_oe=%d sbu_sel=%d usb_dir=%d\n",
		gpiod_get_value_cansleep(dp.aux_oe),
		gpiod_get_value_cansleep(dp.sbu),
		gpiod_get_value_cansleep(dp.usb_dir));
	return 0;
}

static int cmd_clk(void)
{
	int i, ret;

	if (done(DONE_CLK))
		return 0;
	for (i = 0; i < ARRAY_SIZE(phy_clk_names); i++) {
		dp.clks[i] = of_clk_get_by_name(dp.phy_np, phy_clk_names[i]);
		if (IS_ERR(dp.clks[i])) {
			ret = PTR_ERR(dp.clks[i]);
			goto err;
		}
		ret = clk_prepare_enable(dp.clks[i]);
		if (ret) {
			clk_put(dp.clks[i]);
			goto err;
		}
		pr_info("clk %s enabled, %lu Hz\n", phy_clk_names[i],
			clk_get_rate(dp.clks[i]));
	}
	set_bit(DONE_CLK, &dp.done);
	return 0;
err:
	while (i--) {
		clk_disable_unprepare(dp.clks[i]);
		clk_put(dp.clks[i]);
	}
	return ret;
}

static int cmd_gates(void)
{
	static const u32 gat[] = { CMU_GAT_DP_PCLK, CMU_GAT_DP_GTC };
	static const u32 qch[] = { CMU_QCH_DP_PCLK, CMU_QCH_DP_GTC };
	int i, ret;

	for (i = 0; i < ARRAY_SIZE(gat); i++) {
		ret = wr_cmu(gat[i], GAT_MANUAL | GAT_CG_VAL | GAT_AUTO,
			     GAT_MANUAL | GAT_CG_VAL);
		if (ret)
			return ret;
		ret = wr_cmu(qch[i], QCH_ENABLE | QCH_CLOCK_REQ, QCH_CLOCK_REQ);
		if (ret)
			return ret;
		rd_announce("gate", dp.cmu, CMU_HSI0_BASE, gat[i]);
		rd_announce("qch", dp.cmu, CMU_HSI0_BASE, qch[i]);
	}
	set_bit(DONE_GATES, &dp.done);
	return 0;
}

static int cmd_link(void)
{
	static const u32 regs[] = {
		SYS_VERSION, SYS_SW_RESET, SYS_CLK_CONTROL, 0x0c, 0x10,
		SYS_SW_FUNC_EN, SYS_COMMON_FUNC_EN, 0x1c, 0x20, 0x24,
		SYS_HPD_CONTROL, SYS_PLL_LOCK, AUX_CONTROL, AUX_REQ_CONTROL,
		AUX_CMD_CONTROL, AUX_MONITOR_1,
	};
	u32 ver = 0;
	int i;

	if (!done(DONE_GATES))
		return -EPERM;
	for (i = 0; i < ARRAY_SIZE(regs); i++) {
		u32 v = rd_announce("dp", dp.link, DP_LINK_BASE, regs[i]);

		if (regs[i] == SYS_VERSION) {
			ver = v;
			/* not clocked or firewalled: stop before going on */
			if (!ver || ver == 0xffffffff)
				return -EIO;
		}
	}
	set_bit(DONE_LINK, &dp.done);
	return 0;
}

static int cmd_iso(void)
{
	u32 old = 0;
	int ret;

	if (!done(DONE_CLK))
		return -EPERM;
	ret = pmu_read(PMU_PHY_USBDP, &old);
	if (ret)
		return ret;
	if (!(old & BIT(0))) {
		if (dp.nundo >= ARRAY_SIZE(dp.undo))
			return -ENOSPC;
		dp.undo[dp.nundo++] = (struct undo){ NULL, PMU_PHY_USBDP, old,
						     BIT(0) };
		ret = regmap_update_bits(dp.pmu, PMU_PHY_USBDP, BIT(0), BIT(0));
		if (ret)
			return ret;
		usleep_range(1000, 2000);
		pmu_read(PMU_PHY_USBDP, &old);
		if (!(old & BIT(0)))
			return -EIO;
	}
	set_bit(DONE_ISO, &dp.done);
	return 0;
}

/*
 * Vendor ctrl_pma_ready() without its two USB link writes (CLKRST
 * LINK_PCLK_SEL and LINKCTRL FORCE_PIPE_EN): those move the pipe clock of
 * the running high-speed xHCI, and AUX does not need them.
 */
static int cmd_apb(void)
{
	if (!done(DONE_ISO))
		return -EPERM;
	if (decon_busy())
		return -EBUSY;
	rd_announce("secpmactl", dp.combo, COMBO_BASE, SECPMACTL);
	wr_combo(SECPMACTL,
		 PMA_REF_FREQ_SEL | PMA_LCPLL_REF_SEL | PMA_ROPLL_REF_SEL |
		 PMA_LOW_PWR | PMA_APB_SW_RST | PMA_TRSV_SW_RST |
		 PMA_CMN_SW_RST | PMA_INIT_SW_RST,
		 FIELD_PREP(PMA_REF_FREQ_SEL, 1) | PMA_LOW_PWR |
		 PMA_APB_SW_RST | PMA_TRSV_SW_RST | PMA_CMN_SW_RST |
		 PMA_INIT_SW_RST);
	msleep(2);
	wr_combo(SECPMACTL, PMA_LOW_PWR, 0);
	udelay(10);
	wr_combo(SECPMACTL, PMA_APB_SW_RST, 0);
	msleep(2);
	rd_announce("secpmactl", dp.combo, COMBO_BASE, SECPMACTL);
	set_bit(DONE_APB, &dp.done);
	return 0;
}

static int cmd_canary(void)
{
	static const u32 regs[] = {
		CMN_REG0008, CMN_REG000A, CMN_REG00B8, CMN_REG00B9,
		CMN_REG00BD, CMN_REG01C0, TRSV_REG0413, TRSV_REG0813,
	};
	int i, ret = pma_accessible();

	if (ret)
		return ret;
	for (i = 0; i < ARRAY_SIZE(regs); i++)
		rd_announce("pma", dp.pma, PHY_PMA_BASE, regs[i]);
	set_bit(DONE_CANARY, &dp.done);
	return 0;
}

static int cmd_phy(void)
{
	bool cc2 = orient == 2;
	u32 mux, t0413, t0813, lock = 0;
	int i, ret;

	if (decon_busy())
		return -EBUSY;
	ret = pma_accessible();
	if (ret)
		return ret;
	if (!done(DONE_CANARY) || !done(DONE_LINK))
		return -EPERM;
	if (orient != 1 && orient != 2) {
		pr_err("set orient=1 or 2\n");
		return -EINVAL;
	}

	/* vendor displayport_reg_phy_mode_setting() */
	if (pins[0] == 'C') {
		mux = 0xf;
		t0413 = 0xa1;
		t0813 = 0xa1;
	} else if (pins[0] == 'D') {
		mux = cc2 ? 0xc : 0x3;
		t0413 = cc2 ? 0x01 : 0xa1;
		t0813 = cc2 ? 0xa1 : 0x01;
	} else {
		return -EINVAL;
	}

	link_down();

	/* DP PHY resets asserted while configuring */
	wr_pma(CMN_REG00BD, BIT(1), 0);
	udelay(2);
	wr_pma(CMN_REG00BD, BIT(0), 0);
	udelay(2);

	/* vendor phy_init_setting(), plus t2s AUX_EN */
	wr_pma(CMN_REG0189, 0xf0, 0xf0);
	wr_pma(CMN_REG0008, BIT(3) | BIT(2), BIT(2));
	wr_pma(CMN_REG000A, 0x78, 0x78);
	wr_pma(CMN_REG005E, 0x0e, 0x02);
	wr_pma(CMN_REG0194, 0x10, 0x10);
	wr_pma(CMN_REG00B1, 0xff, 0x10);
	for (i = 0; i < 4; i++)
		wr_pma(CMN_REG00AC + 4 * i, 0x1f, 0x02);
	wr_pma(CMN_REG0105, 0x03, 0x01);
	if (ropll)
		wr_pma(0x0144, 0x40, 0x40);	/* CMN0051 ROPLL_EN, as t2s */

	wr_pma(CMN_REG00B8, 0x0f, mux);
	wr_pma(CMN_REG00B9, 0x0f, mux);
	wr_pma(TRSV_REG0413, 0xa1, t0413);
	wr_pma(TRSV_REG0813, 0xa1, t0813);

	/* release PMA init/common/lane resets, then the DP resets */
	ret = wr_combo(SECPMACTL,
		       PMA_TRSV_SW_RST | PMA_CMN_SW_RST | PMA_INIT_SW_RST, 0);
	if (ret)
		return ret;
	udelay(10);
	wr_pma(CMN_REG00BD, BIT(1), BIT(1));
	udelay(2);
	ret = wr_pma(CMN_REG00BD, BIT(0), BIT(0));
	if (ret)
		return ret;

	for (i = 0; i < 1000; i++) {
		lock = readl(dp.link + SYS_PLL_LOCK);
		if (lock & BIT(4))
			break;
		usleep_range(10, 20);
	}
	pr_info("phy: PLL_LOCK_CONTROL=%08x CMN01C0=%08x\n", lock,
		readl(dp.pma + CMN_REG01C0));
	dp.phy_orient = orient;
	set_bit(DONE_PHY, &dp.done);
	return 0;
}

static int cmd_aux(void)
{
	int i, ret;

	if (!done(DONE_LINK))
		return -EPERM;
	if (decon_busy())
		return -EBUSY;
	link_down();
	/* vendor sw_reset(): system clock from the oscillator first */
	ret = wr_link(SYS_CLK_CONTROL, CLK_TXCLK_SEL, 0);
	if (ret)
		return ret;
	udelay(1);
	raw_link(SYS_SW_RESET, BIT(0), BIT(0));
	for (i = 0; i < 10 && (readl(dp.link + SYS_SW_RESET) & BIT(0)); i++)
		udelay(1);
	if (readl(dp.link + SYS_SW_RESET) & BIT(0))
		return -ETIMEDOUT;
	wr_link(SYS_COMMON_FUNC_EN, PCS_FUNC_EN | AUX_FUNC_EN,
		PCS_FUNC_EN | AUX_FUNC_EN);
	ret = wr_link(SYS_SW_FUNC_EN, BIT(0), BIT(0));
	if (ret)
		return ret;
	ret = wr_link(AUX_CONTROL, AUX_PN_INV | AUX_TOUT_MODE, AUX_TOUT_MODE);
	if (ret)
		return ret;
	set_bit(DONE_AUX, &dp.done);
	return 0;
}

static int cmd_gpio(void)
{
	int ret;

	/* select first, then enable the switch (OE is active low) */
	ret = gpiod_direction_output(dp.sbu, !!sbu_sel);
	if (ret)
		return ret;
	ret = gpiod_direction_output(dp.aux_oe, 0);
	if (ret)
		return ret;
	dp.gpio_driven = true;
	pr_info("gpio: sbu_sel=%d aux_oe=0 (switch on), usb_dir reads %d\n",
		!!sbu_sel, gpiod_get_value_cansleep(dp.usb_dir));
	set_bit(DONE_GPIO, &dp.done);
	return 0;
}

static int aux_once(u32 comm, u32 addr, u32 len, const u8 *tx, u8 *rx,
		    bool addr_only)
{
	u32 m1, m2, i;
	int cnt = 5000;

	raw_link(AUX_BUF_CLEAR, BIT(0), BIT(0));
	raw_link(AUX_CMD_CONTROL, AUX_DEFER_EN, AUX_DEFER_EN);
	raw_link(AUX_CONTROL, AUX_TOUT_MODE | AUX_PN_INV,
		 AUX_TOUT_MODE | (pn_inv ? AUX_PN_INV : 0));
	raw_link(AUX_REQ_CONTROL, 0xfu << 28, comm << 28);
	raw_link(AUX_REQ_CONTROL, 0xfffff << 8, addr << 8);
	if (len)
		raw_link(AUX_REQ_CONTROL, 0x3f, len - 1);
	if (tx)
		for (i = 0; i < len; i++)
			raw_link(AUX_TX_DATA0 + (i / 4) * 4,
				 0xffu << ((i % 4) * 8),
				 (u32)tx[i] << ((i % 4) * 8));
	raw_link(AUX_ADDR_ONLY, BIT(0), addr_only);
	raw_link(AUX_TRAN_START, BIT(0), BIT(0));
	while ((readl(dp.link + AUX_TRAN_START) & BIT(0)) && --cnt)
		usleep_range(10, 20);
	if (addr_only)
		raw_link(AUX_ADDR_ONLY, BIT(0), 0);
	if (!cnt)
		return -ETIMEDOUT;
	m1 = readl(dp.link + AUX_MONITOR_1);
	m2 = readl(dp.link + AUX_MONITOR_2);
	if ((m1 & AUX_CMD_STATUS) || m2) {
		pr_info("AUX comm=%x addr=%x failed: mon1=%08x mon2=%08x\n",
			comm, addr, m1, m2);
		return -EIO;
	}
	if (rx)
		for (i = 0; i < len; i++)
			rx[i] = readl(dp.link + AUX_RX_DATA0 + (i / 4) * 4) >>
				((i % 4) * 8);
	return 0;
}

static int aux_xfer(u32 comm, u32 addr, u32 len, const u8 *tx, u8 *rx,
		    bool addr_only)
{
	int attempt, ret = -EIO;

	for (attempt = 0; attempt < 3 && ret; attempt++) {
		ret = aux_once(comm, addr, len, tx, rx, addr_only);
		if (ret)
			usleep_range(500, 1000);
	}
	return ret;
}

static bool aux_ready(void)
{
	return done(DONE_PHY) && done(DONE_AUX) && done(DONE_GPIO);
}

static int cmd_dpcd(void)
{
	u8 b[16];
	int ret;

	if (!aux_ready())
		return -EPERM;
	ret = aux_xfer(AUX_DPCD_READ, 0, sizeof(b), NULL, b, false);
	pr_info("DPCD read: ret %d (sbu_sel=%d pn_inv=%d)\n", ret,
		!!sbu_sel, !!pn_inv);
	if (ret)
		return ret;
	memcpy(dp.dpcd, b, sizeof(b));
	dp.dpcd_ok = true;
	pr_info("DPCD 000: %16ph\n", b);
	pr_info("DPCD rev %u.%u, max rate 0x%02x (%u.%02u Gbps/lane), max lanes %u%s%s\n",
		b[0] >> 4, b[0] & 0xf, b[1], b[1] * 27 / 100, b[1] * 27 % 100,
		b[2] & 0x1f, b[2] & 0x80 ? " enhanced-framing" : "",
		b[2] & 0x40 ? " tps3" : "");
	return 0;
}

static int cmd_sweep(void)
{
	int old_sbu = sbu_sel, old_pn = pn_inv, s, p, good = -1;
	u8 rev;

	if (!aux_ready())
		return -EPERM;
	for (s = 0; s < 2; s++) {
		for (p = 0; p < 2; p++) {
			int ret;

			sbu_sel = s;
			pn_inv = p;
			gpiod_set_value_cansleep(dp.sbu, s);
			msleep(20);
			rev = 0;
			ret = aux_xfer(AUX_DPCD_READ, 0, 1, NULL, &rev, false);
			pr_info("sweep sbu_sel=%d pn_inv=%d: ret %d rev %02x\n",
				s, p, ret, rev);
			if (!ret && rev && rev != 0xff && good < 0)
				good = s * 2 + p;
		}
	}
	/* leave the first working combination selected */
	sbu_sel = good < 0 ? old_sbu : good >> 1;
	pn_inv = good < 0 ? old_pn : good & 1;
	gpiod_set_value_cansleep(dp.sbu, !!sbu_sel);
	pr_info("sweep: now sbu_sel=%d pn_inv=%d%s\n", sbu_sel, pn_inv,
		good < 0 ? " (nothing worked)" : "");
	return good < 0 ? -EIO : 0;
}

static bool block_sum_ok(const u8 *b)
{
	u8 sum = 0;
	int i;

	for (i = 0; i < 128; i++)
		sum += b[i];
	return !sum;
}

/*
 * One EDID block. Reads 144 bytes because t2s saw its sink prepend a byte;
 * the alignment is chosen by header and checksum, not assumed.
 */
static int edid_block(int block, u8 *out)
{
	static const u8 hdr[8] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
	u8 tmp[144], offset = (block & 1) * 128, segment = block >> 1;
	int i, off, ret;

	if (segment) {
		ret = aux_xfer(AUX_I2C_WRITE, 0x30, 1, &segment, NULL, false);
		if (ret)
			return ret;
	}
	ret = aux_xfer(AUX_I2C_WRITE, 0x50, 0, NULL, NULL, true);
	if (ret)
		return ret;
	ret = aux_xfer(AUX_I2C_WRITE, 0x50, 1, &offset, NULL, false);
	if (ret)
		return ret;
	for (i = 0; i < sizeof(tmp); i += 16) {
		ret = aux_xfer(AUX_I2C_READ, 0x50, 16, NULL, tmp + i, false);
		if (ret)
			return ret;
	}
	ret = aux_xfer(AUX_I2C_WRITE, 0x50, 0, NULL, NULL, true);
	if (ret)
		return ret;

	for (off = 0; off < 2; off++) {
		if (!block && memcmp(tmp + off, hdr, sizeof(hdr)))
			continue;
		if (!block_sum_ok(tmp + off))
			continue;
		if (off)
			pr_info("EDID block %d shifted by %d byte\n", block, off);
		memcpy(out, tmp + off, 128);
		return 0;
	}
	pr_info("EDID block %d bad header/checksum\n", block);
	print_hex_dump(KERN_INFO, "p3s_dp raw: ", DUMP_PREFIX_OFFSET, 16, 1,
		       tmp, sizeof(tmp), false);
	return -EBADMSG;
}

static int cmd_edid(void)
{
	int block, blocks = 1, ret;

	if (!aux_ready())
		return -EPERM;
	dp.edid_blob.size = 0;
	for (block = 0; block < blocks; block++) {
		u8 *b = dp.edid + block * 128;

		ret = edid_block(block, b);
		if (ret)
			return ret;
		if (!block)
			blocks = min_t(int, 1 + b[126], sizeof(dp.edid) / 128);
		dp.edid_blob.size = (block + 1) * 128;
		print_hex_dump(KERN_INFO, "p3s_dp EDID: ", DUMP_PREFIX_OFFSET,
			       16, 1, b, 128, false);
	}
	pr_info("EDID ok, %d block(s)\n", blocks);
	return 0;
}

static int dpcd_wr(u32 addr, const u8 *data, u32 len)
{
	int ret = aux_xfer(AUX_DPCD_WRITE, addr, len, data, NULL, false);

	pr_info("DPCD W %03x: %*ph (ret %d)\n", addr, (int)len, data, ret);
	return ret;
}

static int dpcd_rd(u32 addr, u8 *data, u32 len)
{
	return aux_xfer(AUX_DPCD_READ, addr, len, NULL, data, false);
}

static int cmd_dpcdrd(int argc, const u32 *argv)
{
	u8 b[16];
	int ret;

	if (argc != 2 || argv[0] > 0xfffff || !argv[1] || argv[1] > sizeof(b))
		return -EINVAL;
	if (!aux_ready())
		return -EPERM;
	ret = dpcd_rd(argv[0], b, argv[1]);
	if (!ret)
		pr_info("DPCD %05x: %*ph\n", argv[0], (int)argv[1], b);
	return ret;
}

/*
 * Vendor phy_tune_parameters[swing][pre-emphasis] = {amp, post, pre, idrv,
 * accdrv}, verbatim.
 */
static const u8 phy_tune[4][4][5] = {
	{ { 0x23, 0x10, 0x42, 0x82, 0x00 }, { 0x28, 0x15, 0x42, 0x82, 0x00 },
	  { 0x27, 0x17, 0x43, 0x82, 0x00 }, { 0x2b, 0x1b, 0x43, 0x83, 0x30 } },
	{ { 0x27, 0x10, 0x42, 0x82, 0x00 }, { 0x2b, 0x14, 0x42, 0x83, 0x30 },
	  { 0x2b, 0x18, 0x43, 0x83, 0x30 }, { 0x2b, 0x18, 0x43, 0x83, 0x30 } },
	{ { 0x27, 0x10, 0x43, 0x83, 0x30 }, { 0x2b, 0x17, 0x43, 0x83, 0x38 },
	  { 0x2b, 0x17, 0x43, 0x83, 0x38 }, { 0x2b, 0x17, 0x43, 0x83, 0x38 } },
	{ { 0x2b, 0x10, 0x43, 0x83, 0x30 }, { 0x2b, 0x10, 0x43, 0x83, 0x30 },
	  { 0x2b, 0x10, 0x43, 0x83, 0x30 }, { 0x2b, 0x10, 0x43, 0x83, 0x30 } },
};

/* vendor dp_sw_sel = !gpio(usb_con_sel), displayport_drv.c */
static int get_sw_sel(void)
{
	int v;

	if (sw_sel == 0 || sw_sel == 1)
		return sw_sel;
	v = gpiod_get_value_cansleep(dp.usb_dir);
	return v < 0 ? v : !v;
}

/* vendor displayport_reg_set_phy_voltage_and_pre_emphasis() */
static int set_levels(int sw, const u8 *v, const u8 *pe)
{
	static const u32 base[4] = { 0x0810, 0x1010, 0x1810, 0x2010 };
	/* DP lane driven by each PHY lane, -1: PHY lane not used */
	static const s8 map[2][2][4] = {
		{ { 0, 1, 3, 2 }, { 2, 3, 1, 0 } },		/* pins C */
		{ { 0, 1, -1, -1 }, { -1, -1, 1, 0 } },		/* pins D */
	};
	int phy, i, ret;

	for (phy = 0; phy < 4; phy++) {
		int l = map[pins[0] == 'D'][sw][phy];

		if (l < 0)
			continue;
		for (i = 0; i < 5; i++) {
			ret = set_pma(base[phy] + i * 4, ~0u,
				      phy_tune[v[l]][pe[l]][i]);
			if (ret)
				return ret;
		}
	}
	return 0;
}

/* vendor displayport_reg_set_training_pattern(); 0 = normal data */
static int set_pattern(int tps)
{
	int ret;

	ret = set_link(PCS_TEST_PATTERN, 0x7, 0);
	if (!ret)
		ret = set_link(PCS_CONTROL, PCS_TRAIN_PATTERN,
			       FIELD_PREP(PCS_TRAIN_PATTERN, tps));
	if (!ret)
		ret = set_link(PCS_CONTROL, SCRAMBLE_BYPASS,
			       tps ? SCRAMBLE_BYPASS : 0);
	return ret;
}

/*
 * PHY and link setup for one rate: vendor displayport_full_link_training()
 * from phy_reset(1) to wait_phy_pll_lock().
 */
static int link_setup(u8 code, int n, int sw, bool enh)
{
	bool cc_d = pins[0] == 'D';
	u32 mux = cc_d ? (sw ? 0xc : 0x3) : 0xf;
	u32 lock = 0;
	u8 b[2];
	int i, ret = 0;

	link_down();

	/* vendor displayport_reg_phy_reset(1): oscillator, then resets */
	ret |= set_link(SYS_CLK_CONTROL, CLK_TXCLK_SEL_MODE, CLK_TXCLK_SEL_MODE);
	ret |= set_link(SYS_CLK_CONTROL, CLK_TXCLK_SEL, 0);
	ret |= set_pma(CMN_REG00BD, BIT(1), 0);
	udelay(2);
	ret |= set_pma(CMN_REG00BD, BIT(0), 0);
	udelay(2);
	if (ret)
		return -ENOSPC;

	/* vendor phy_init_setting(); AUX_EN as stage A left it */
	ret |= set_pma(CMN_REG0189, 0xf0, 0xf0);
	ret |= set_pma(CMN_REG0008, BIT(3), 0);
	ret |= set_pma(CMN_REG000A, 0x78, 0x78);
	ret |= set_pma(CMN_REG005E, 0x0e, 0x02);
	ret |= set_pma(CMN_REG0194, 0x10, 0x10);
	ret |= set_pma(CMN_REG00B1, 0xff, 0x10);
	for (i = 0; i < 4; i++)
		ret |= set_pma(CMN_REG00AC + 4 * i, 0x1f, 0x02);
	ret |= set_pma(CMN_REG0105, 0x03, 0x01);
	if (ropll)
		ret |= set_pma(0x0144, 0x40, 0x40);	/* CMN0051 ROPLL_EN, as t2s */

	/* vendor phy_set_link_bw(): RBR 0, HBR 1 */
	ret |= set_pma(CMN_REG00B9, DP_TX_LINK_BW,
		       FIELD_PREP(DP_TX_LINK_BW, code == 0x0a ? 1 : 0));
	/* vendor phy_mode_setting() */
	ret |= set_pma(CMN_REG00B8, 0x0f, mux);
	ret |= set_pma(CMN_REG00B9, 0x0f, mux);
	ret |= set_pma(TRSV_REG0413, 0xa1, cc_d && sw ? 0x01 : 0xa1);
	ret |= set_pma(TRSV_REG0813, 0xa1, cc_d && !sw ? 0x01 : 0xa1);
	/* vendor phy_ssc_enable() */
	ret |= set_pma(CMN_REG00B8, SSC_EN, ssc ? SSC_EN : 0);

	/* vendor function_enable() SST1, set_lane_map_config() */
	ret |= set_link(SYS_SW_FUNC_SST1, SST_VIDEO_FUNC_EN, SST_VIDEO_FUNC_EN);
	ret |= set_link(PCS_LANE_CONTROL, 0x3333, sw ? 0x1023 : 0x2310);
	ret |= set_link(SYS_LANE_COUNT, 0x7, n);
	ret |= set_link(SST1_MAIN_CONTROL, ENHANCED_MODE,
			enh ? ENHANCED_MODE : 0);
	if (ret)
		return -ENOSPC;
	usleep_range(60, 70);

	/* vendor phy_reset(0) */
	set_pma(CMN_REG00BD, BIT(1), BIT(1));
	udelay(2);
	set_pma(CMN_REG00BD, BIT(0), BIT(0));
	udelay(2);

	b[0] = code;
	b[1] = n | (enh ? 0x80 : 0);
	ret = dpcd_wr(0x100, b, 2);
	if (ret)
		return ret;
	b[0] = ssc ? 0x10 : 0;	/* DOWNSPREAD_CTRL, not in vendor */
	b[1] = 0x01;		/* 8b/10b, not in vendor */
	ret = dpcd_wr(0x107, b, 2);
	if (ret)
		return ret;

	for (i = 0; i < 1000; i++) {
		lock = readl(dp.link + SYS_PLL_LOCK);
		if (lock & BIT(4))
			break;
		usleep_range(10, 20);
	}
	pr_info("train: PLL_LOCK=%08x CMN00B8=%08x CMN00B9=%08x CMN01C0=%08x\n",
		lock, readl(dp.pma + CMN_REG00B8), readl(dp.pma + CMN_REG00B9),
		readl(dp.pma + CMN_REG01C0));
	if (!(lock & BIT(4))) {
		pr_err("train: PLL did not lock, staying on the oscillator\n");
		return -ETIMEDOUT;
	}
	ret = set_link(SYS_CLK_CONTROL, CLK_TXCLK_SEL, CLK_TXCLK_SEL);
	if (ret)
		return ret;
	dp.txclk = true;
	return 0;
}

/* Write the drive levels to PHY and sink (DPCD 0x103-0x106). */
static int send_levels(int n, int sw, const u8 *v, const u8 *pe)
{
	u8 set[4];
	int i, ret = set_levels(sw, v, pe);

	if (ret)
		return ret;
	/* vendor get_voltage_and_pre_emphasis_max_reach() */
	for (i = 0; i < 4; i++)
		set[i] = v[i] | (v[i] >= 3 ? BIT(2) : 0) |
			 (pe[i] << 3) | (pe[i] >= 3 ? BIT(5) : 0);
	return dpcd_wr(0x103, set, n);
}

/* Read DPCD 0x202-0x207 and print it per lane. */
static int read_status(int n, const char *phase, int iter, u8 *st)
{
	int i, ret = dpcd_rd(0x202, st, 6);

	if (ret)
		return ret;
	memcpy(dp.lane_st, st, sizeof(dp.lane_st));
	pr_info("train: %s #%d DPCD 202-207 = %6ph\n", phase, iter, st);
	for (i = 0; i < n; i++) {
		u8 s = st[i / 2] >> (4 * (i & 1));
		u8 a = st[4 + i / 2] >> (4 * (i & 1));

		pr_info("train:   lane%d CR=%d EQ=%d LOCK=%d  sink wants swing=%d pre=%d\n",
			i, !!(s & 1), !!(s & 2), !!(s & 4), a & 3, (a >> 2) & 3);
	}
	pr_info("train:   interlane_align=%d\n", st[2] & 1);
	return 0;
}

static bool lanes_have(int n, const u8 *st, u8 bits)
{
	int i;

	for (i = 0; i < n; i++)
		if (((st[i / 2] >> (4 * (i & 1))) & bits) != bits)
			return false;
	return true;
}

static void get_adjust(const u8 *st, u8 *v, u8 *pe)
{
	int i;

	for (i = 0; i < 4; i++) {
		u8 a = st[4 + i / 2] >> (4 * (i & 1));

		v[i] = a & 3;
		pe[i] = (a >> 2) & 3;
	}
}

/* 0: trained, -EAGAIN: try a lower rate, other: give up */
static int train_rate(u8 code, int n, int sw, bool enh, unsigned int interval)
{
	u8 v[4] = {}, pe[4] = {}, old[4], st[6], b;
	int i, iter, same = 0, ret;

	pr_info("train: rate 0x%02x lanes %d sw_sel %d enhanced %d ssc %d\n",
		code, n, sw, enh, ssc);
	ret = link_setup(code, n, sw, enh);
	if (ret)
		return ret;

	/* clock recovery */
	ret = set_pattern(1);
	if (ret)
		return ret;
	b = 0x21;	/* TPS1, scrambling disabled */
	ret = dpcd_wr(0x102, &b, 1);
	if (ret)
		return ret;
	for (iter = 0; ; iter++) {
		ret = send_levels(n, sw, v, pe);
		if (ret)
			return ret;
		if (interval)
			msleep(interval * 4);
		else
			usleep_range(100, 200);
		ret = read_status(n, "CR", iter, st);
		if (ret)
			return ret;
		if (lanes_have(n, st, 0x1))
			break;
		/* DP spec: max swing, 5 tries at one swing, 10 in total */
		for (i = 0; i < n && v[i] == 3; i++)
			;
		if (i == n || same >= 4 || iter >= 9) {
			pr_info("train: clock recovery failed\n");
			return -EAGAIN;
		}
		memcpy(old, v, sizeof(v));
		get_adjust(st, v, pe);
		same = memcmp(old, v, n) ? 0 : same + 1;
	}

	/* channel equalisation */
	ret = set_pattern(2);
	if (ret)
		return ret;
	b = 0x22;	/* TPS2, scrambling disabled */
	ret = dpcd_wr(0x102, &b, 1);
	if (ret)
		return ret;
	get_adjust(st, v, pe);
	for (iter = 0; iter < 6; iter++) {
		ret = send_levels(n, sw, v, pe);
		if (ret)
			return ret;
		if (interval)
			msleep(interval * 4);
		else
			usleep_range(400, 500);
		ret = read_status(n, "EQ", iter, st);
		if (ret)
			return ret;
		if (!lanes_have(n, st, 0x1)) {
			pr_info("train: clock recovery lost during EQ\n");
			return -EAGAIN;
		}
		if (lanes_have(n, st, 0x7) && (st[2] & 1)) {
			ret = set_pattern(0);
			if (ret)
				return ret;
			b = 0;
			return dpcd_wr(0x102, &b, 1);
		}
		get_adjust(st, v, pe);
	}
	pr_info("train: equalisation failed\n");
	return -EAGAIN;
}

static int cmd_train(void)
{
	u8 caps[16], interval = 0, b;
	u8 codes[2] = { 0x0a, 0x06 };
	int i, ncodes = 2, n, sw, ret;
	bool enh;

	if (!aux_ready())
		return -EPERM;
	if (decon_busy())
		return -EBUSY;
	ret = pma_accessible();
	if (ret)
		return ret;
	if (done(DONE_BIST)) {
		pr_err("train: run bistoff first\n");
		return -EBUSY;
	}
	if (rate) {
		if (rate != 0x0a && rate != 0x06)
			return -EINVAL;
		codes[0] = rate;
		ncodes = 1;
	}
	if (lanes != 1 && lanes != 2 && lanes != 4)
		return -EINVAL;
	sw = get_sw_sel();
	if (sw < 0)
		return sw;
	clear_bit(DONE_TRAIN, &dp.done);

	dp.sink_touched = true;
	b = 1;		/* D0; the sink may need a retry to wake */
	ret = dpcd_wr(0x600, &b, 1);
	if (ret)
		ret = dpcd_wr(0x600, &b, 1);
	msleep(20);
	ret = dpcd_rd(0, caps, sizeof(caps));
	if (ret)
		return ret;
	if (!dpcd_rd(0x00e, &interval, 1))
		interval &= 0x7f;
	n = min3(lanes, caps[2] & 0x1f, pins[0] == 'D' ? 2 : 4);
	if (n == 3 || !n)
		n = n ? 2 : 1;
	enh = caps[2] & 0x80;
	pr_info("train: sink caps %4ph interval %u, usb_dir %d -> sw_sel %d\n",
		caps, interval, gpiod_get_value_cansleep(dp.usb_dir), sw);

	ret = -EINVAL;
	for (i = 0; i < ncodes; i++) {
		if (!rate && codes[i] > caps[1])
			continue;
		dp.link_rate = codes[i];
		dp.link_lanes = n;
		ret = train_rate(codes[i], n, sw, enh, interval);
		if (ret != -EAGAIN)
			break;
	}
	if (ret) {
		set_pattern(0);
		b = 0;
		dpcd_wr(0x102, &b, 1);
		pr_info("train: RESULT FAIL %d rate 0x%02x lanes %u sw_sel %d status %3ph\n",
			ret, dp.link_rate, dp.link_lanes, sw, dp.lane_st);
		return ret == -EAGAIN ? -EIO : ret;
	}
	set_bit(DONE_TRAIN, &dp.done);
	pr_info("train: RESULT OK rate 0x%02x lanes %u sw_sel %d status %3ph\n",
		dp.link_rate, dp.link_lanes, sw, dp.lane_st);
	return 0;
}

struct dp_mode {
	u32 id, khz;
	u32 ha, hfp, hsync, hbp;
	u32 va, vfp, vsync, vbp;
	bool neg;	/* both sync polarities negative */
};

/* include/uapi/linux/v4l2-dv-timings.h */
static const struct dp_mode modes[] = {
	{ 0x1080, 148500, 1920, 88, 44, 148, 1080, 4, 5, 36, false },
	{ 0x720, 74250, 1280, 110, 40, 220, 720, 5, 5, 20, false },
	{ 0x480, 25175, 640, 16, 96, 48, 480, 10, 2, 33, true },
};

/* vendor displayport_reg_set_video_clock() */
static int set_video_clock(u32 khz, u32 ls_khz)
{
	int ret = 0;

	ret |= set_link(SST1_MVID_MASTER, ~0u, khz >> 2);
	ret |= set_link(SST1_NVID_MASTER, ~0u, ls_khz);
	ret |= set_link(SST1_MAIN_CONTROL, MVID_MODE, MVID_MODE);
	ret |= set_link(SST1_MVID_SFR, ~0u, khz);
	ret |= set_link(SST1_NVID_SFR, ~0u, ls_khz);
	return ret;
}

/* vendor displayport_reg_set_active_symbol(), 8 bpc */
static int set_active_symbol(u32 khz, u32 ls_khz, u32 n)
{
	u64 tu_off, tu_on;
	u32 int_off, frac_off, int_on, frac_on, thr_off, thr_on;
	int ret = 0;

	tu_off = div_u64((u64)khz * 24 * 32 * 10000000000ULL, n * ls_khz * 8);
	tu_on = div_u64(tu_off * 1000, 976);
	int_off = div64_u64(tu_off, 10000000000ULL);
	frac_off = div_u64(tu_off - int_off * 10000000000ULL, 10);
	int_on = div64_u64(tu_on, 10000000000ULL);
	frac_on = div_u64(tu_on - int_on * 10000000000ULL, 10);
	thr_off = int_off <= 2 ? 7 : int_off <= 5 ? 8 : 9;
	thr_on = int_on <= 2 ? 7 : int_on <= 5 ? 8 : 9;
	pr_info("bist: TU int %u frac %u thr %u\n", int_off, frac_off, thr_off);

	ret |= set_link(SST1_TU_MODE, BIT(0), BIT(0));
	ret |= set_link(SST1_TU_THR_SEL_OFF, BIT(0), BIT(0));
	ret |= set_link(SST1_TU_THR_SEL_ON, BIT(0), BIT(0));
	ret |= set_link(SST1_TU_INT_OFF, 0x3f, int_off);
	ret |= set_link(SST1_TU_FRAC_OFF, 0x3fffffff, frac_off);
	ret |= set_link(SST1_TU_THR_OFF, 0x0f, thr_off);
	ret |= set_link(SST1_TU_INT_ON, 0x3f, int_on);
	ret |= set_link(SST1_TU_FRAC_ON, 0x3fffffff, frac_on);
	ret |= set_link(SST1_TU_THR_ON, 0x0f, thr_on);
	return ret;
}

static void video_report(void)
{
	static const u32 regs[] = {
		SYS_CLK_CONTROL, SYS_LANE_COUNT, SYS_SW_FUNC_SST1, SYS_PLL_LOCK,
		MST_STREAM_1_ENABLE, PCS_CONTROL, PCS_LANE_CONTROL,
		SST1_MAIN_CONTROL, SST1_MVID_MON, SST1_VIDEO_CONTROL,
		SST1_VIDEO_ENABLE, SST1_BIST_CONTROL, SST1_DEBUG_FSM,
		SST1_DEBUG_MAPI,
	};
	u8 st[6];
	int i;

	msleep(100);
	for (i = 0; i < ARRAY_SIZE(regs); i++)
		rd_announce("video", dp.link, DP_LINK_BASE, regs[i]);
	msleep(50);
	rd_announce("video again", dp.link, DP_LINK_BASE, SST1_DEBUG_FSM);
	/* 200 sink count, 205 bit0: sink is receiving a stream in sync */
	if (!dpcd_rd(0x200, st, 6)) {
		memcpy(dp.lane_st, st + 2, sizeof(dp.lane_st));
		pr_info("bist: sink DPCD 200-205 = %6ph (stream in sync: %d)\n",
			st, st[5] & 1);
	}
}

/* vendor displayport_reg_set_video_configuration() */
static int sst1_video_config(const struct dp_mode *m, u32 ls_khz, u32 n)
{
	u32 pol = m->neg ? VSYNC_POL | HSYNC_POL : 0;
	int ret = 0;

	ret |= set_link(SST1_VIDEO_CONTROL,
			DYNAMIC_RANGE | VIDEO_BPC | COLOR_FORMAT | VSYNC_POL |
			HSYNC_POL, FIELD_PREP(VIDEO_BPC, 1) | pol);
	ret |= set_link(SST1_V_TOTAL, ~0u, m->va + m->vfp + m->vsync + m->vbp);
	ret |= set_link(SST1_H_TOTAL, ~0u, m->ha + m->hfp + m->hsync + m->hbp);
	ret |= set_link(SST1_V_ACTIVE, ~0u, m->va);
	ret |= set_link(SST1_V_FP, ~0u, m->vfp);
	ret |= set_link(SST1_V_BP, ~0u, m->vbp);
	ret |= set_link(SST1_H_ACTIVE, ~0u, m->ha);
	ret |= set_link(SST1_H_FP, ~0u, m->hfp);
	ret |= set_link(SST1_H_BP, ~0u, m->hbp);
	ret |= set_video_clock(m->khz, ls_khz);
	ret |= set_active_symbol(m->khz, ls_khz, n);
	ret |= set_link(SST1_MASTER_TIMING, BIT(0), BIT(0));
	ret |= set_link(SST1_MAIN_CONTROL, VIDEO_MODE, 0);
	return ret;
}

static int cmd_bist(int argc, const u32 *argv)
{
	u32 id = argc ? argv[0] : 0x1080;
	u32 type = argc > 1 ? argv[1] : 0;	/* 0: colour bar */
	const struct dp_mode *m = NULL;
	u32 ls_khz, n;
	int i, ret = 0;

	for (i = 0; i < ARRAY_SIZE(modes); i++)
		if (modes[i].id == id)
			m = &modes[i];
	if (!m || type > 2 || argc > 2)
		return -EINVAL;
	if (!done(DONE_TRAIN))
		return -EPERM;
	if (decon_busy())
		return -EBUSY;
	ls_khz = dp.link_rate == 0x0a ? 270000 : 162000;
	n = dp.link_lanes;
	/* payload must fit: pixel clock * 24 bit <= lanes * symbol clock * 8 */
	if ((u64)m->khz * 3 > (u64)n * ls_khz) {
		pr_err("bist: mode %x needs more than %u lanes at 0x%02x\n",
		       id, n, dp.link_rate);
		return -ENOSPC;
	}
	video_stop();
	/* from here on restore/bistoff must stop the stream */
	set_bit(DONE_BIST, &dp.done);
	dp.bist_mode = id;

	ret |= sst1_video_config(m, ls_khz, n);
	/* vendor set_bist_video_configuration(), set_video_bist_mode(1) */
	ret |= set_link(SST1_BIST_CONTROL,
			BIST_TYPE | BIST_USER_DATA_EN | CTS_BIST_EN, type);
	ret |= set_link(SST1_VIDEO_CONTROL, STRM_VALID_FORCE | STRM_VALID_CTRL,
			STRM_VALID_FORCE | STRM_VALID_CTRL);
	ret |= set_link(SST1_BIST_CONTROL, BIST_EN, BIST_EN);
	if (lh) {
		/* vendor displayport_reg_lh_p_ch_power(1) */
		ret |= set_link(SYS_SW_FUNC_SST1, SST_LH_PWR_ON, SST_LH_PWR_ON);
		for (i = 0; i < 20000 && !(readl(dp.link + SYS_SW_FUNC_SST1) &
					   SST_LH_PWR_ON_STATUS); i++)
			udelay(1);
		pr_info("bist: LH_PWR_ON status after %d us\n", i);
	}
	/* vendor displayport_reg_start() */
	ret |= set_link(MST_STREAM_1_ENABLE, BIT(0), BIT(0));
	ret |= set_link(SST1_VIDEO_ENABLE, BIT(0), BIT(0));
	if (ret) {
		video_stop();
		return -ENOSPC;
	}
	pr_info("bist: %ux%u %u kHz type %u running\n", m->ha, m->va, m->khz,
		type);
	video_report();
	return 0;
}

static int cmd_bistoff(void)
{
	video_stop();
	return 0;
}

/*
 * DECON2 + DPP scanout (slice 1). Register offsets from the vendor
 * regs-decon.h / regs-dpp.h / dpu.dtsi; the DECON2, DPP and window values are
 * t2s_dp_probe.c's capture of an Android DeX session.
 */
#define DECON0_BASE		0x19f00000	/* live phone panel: read only */
#define DECON2_BASE		0x19f02000
#define WIN_BASE		0x19f10000	/* window bank, shared */
#define DPIF_SEL2		0x19f2c000	/* DECON_SUB + DPIF_OFFSET(2) */
#define WINCON0_BASE		0x19f30000	/* DECON0: read only */
#define WINCON2_BASE		0x19f50000
#define DPP_DMA_BASE		0x19cb0000	/* + 0x1000 * channel, DPUF0 */
#define DPP_BASE		0x19cd0000
#define DPP_CHANNELS		8		/* 8 and up are DPUF1 */

#define D_FRAME_COUNT		0x004
#define D_GLOBAL_CON		0x020
#define  D_EN_F			BIT(0)
#define  D_EN			BIT(1)
#define  D_RUN			BIT(4)
#define  D_OPMODE_CMD		BIT(8)
#define  D_TEN_BPC		BIT(20)
#define  D_SRESET		BIT(28)
#define D_TRIG_CON		0x030
#define D_SHD_REQ		0x050
#define  D_SHD_GLOBAL		BIT(31)
#define D_INT_PEND		0x070
#define D_INT_PEND_EXTRA	0x074
#define D_BG_COLOR0		0x224
#define D_BG_COLOR1		0x228
#define D_OF_LEVEL		0x2b0

#define SPLASH_BASE		0xfa000000u
#define SIZE_1080P		0x04380780u	/* must match SST1 timing */
#define SCR_W			1920u
#define SCR_H			1080u
#define PANEL_W			1440u
#define PANEL_H			3200u
#define PANEL_SRC		0x0c8005a0u	/* PANEL_H << 16 | PANEL_W */
#define DRAM_BASE		0x80000000u
/* window area of fbat/ram, so that a black buffer stays visible */
#define PLANE_BG		0x400040u

/* One scanout plane; base is read by the DMA, never written. */
struct plane {
	int win, ch;
	u32 fmt;
	u32 base;
	u32 stride, src_h;	/* buffer, in pixels and lines */
	u32 w, h;		/* shown, at most SCR_W x SCR_H, centred */
};

/* Room a decon step needs in the undo table before its first write. */
#define DECON_UNDO_ROOM		160

/* The only DPU windows ever mapped: no SysMMU, no DPUF1. */
static struct dpu_map {
	u32 base, size;
	void __iomem *va;
} dpu_maps[] = {
	{ DECON0_BASE, 0x1000 },	/* DECON0, read only */
	{ DECON2_BASE, 0x1000 },
	{ WIN_BASE, 0x10000 },
	{ DPIF_SEL2, 0x1000 },
	{ WINCON0_BASE, 0x10000 },	/* read only */
	{ WINCON2_BASE, 0x10000 },
	{ DPP_DMA_BASE, DPP_CHANNELS * 0x1000 },
	{ DPP_BASE, DPP_CHANNELS * 0x1000 },
};

static void __iomem *dpu_ptr(u32 phys)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(dpu_maps); i++)
		if (phys >= dpu_maps[i].base &&
		    phys - dpu_maps[i].base < dpu_maps[i].size)
			return dpu_maps[i].va + (phys - dpu_maps[i].base);
	return NULL;
}

/* Never DECON0, its wincons, the owner maps or DBG_INFO_OF_CNT0(2). */
static void __iomem *dpu_wptr(u32 phys)
{
	u32 off = phys - DECON2_BASE;

	if (phys - DECON0_BASE < 0x1000 || phys - WINCON0_BASE < 0x10000 ||
	    (off >= 0x100 && off <= 0x120) || off == 0x570 ||
	    !dpu_ptr(phys)) {
		pr_err("decon: write to %08x refused\n", phys);
		return NULL;
	}
	return dpu_ptr(phys);
}

static u32 dpu_rd(const char *what, u32 phys)
{
	return rd_announce(what, dpu_ptr(phys), phys, 0);
}

/* Logged write with an undo entry. */
static int dpu_set(u32 phys, u32 mask, u32 val)
{
	void __iomem *p = dpu_wptr(phys);

	return p ? wr1(p, phys, 0, mask, val) : -EPERM;
}

/* Strobes and write-1-to-clear bits: no undo. */
static void dpu_strobe(u32 phys, u32 mask, u32 val)
{
	void __iomem *p = dpu_wptr(phys);

	if (p)
		wr_raw(p, phys, 0, mask, val);
}

static int dpu_wait(u32 phys, u32 mask, u32 want, int ms)
{
	void __iomem *p = dpu_ptr(phys);
	int i;

	for (i = 0; i < ms * 10; i++) {
		if ((readl(p) & mask) == want)
			return 0;
		usleep_range(100, 110);
	}
	return (readl(p) & mask) == want ? 0 : -ETIMEDOUT;
}

static const char *fmt_name(u32 fmt)
{
	static const char * const n[] = {
		"ARGB8888", "ABGR8888", "RGBA8888", "BGRA8888",
		"XRGB8888", "XBGR8888", "RGBX8888", "BGRX8888",
	};

	return fmt < ARRAY_SIZE(n) ? n[fmt] : "not 32-bit RGB";
}

/* Owner map entry. 0 = DECON0 and 7 = free are inferred from t2s's tables. */
static u32 owner(u32 map, int i)
{
	return (map >> (4 * (i & 7))) & 0xf;
}

static const char *owner_name(u32 o)
{
	static const char * const n[] = {
		"DECON0 (panel)", "DECON1", "DECON2", "DECON3",
	};

	return o < ARRAY_SIZE(n) ? n[o] : o == 7 ? "free" : "?";
}

struct owners {
	u32 ch, win[2];		/* channels 0-7, windows 0-7 and 8-15 */
};

static int read_owners(struct owners *o)
{
	o->ch = dpu_rd("DECON0 owner ch0-7", DECON0_BASE + 0x100);
	if (o->ch == 0xffffffff)
		return -EIO;
	o->win[0] = dpu_rd("DECON0 owner win0-7", DECON0_BASE + 0x108);
	o->win[1] = dpu_rd("DECON0 owner win8-15", DECON0_BASE + 0x10c);
	return 0;
}

static void recon_channel(int ch, const char *why)
{
	u32 dma = DPP_DMA_BASE + 0x1000 * ch;
	u32 en, ctrl, src, off, img, base, sctrl, ssrc, sbase;

	pr_info("recon2: channel %d (%s)\n", ch, why);
	en = dpu_rd("dma enable", dma);
	ctrl = dpu_rd("dma in_ctrl_0", dma + 0x8);
	src = dpu_rd("dma src_size", dma + 0x10);
	off = dpu_rd("dma src_offset", dma + 0x14);
	img = dpu_rd("dma img_size", dma + 0x18);
	base = dpu_rd("dma base", dma + 0x40);
	sctrl = dpu_rd("dma+0x400 in_ctrl_0", dma + 0x408);
	ssrc = dpu_rd("dma+0x400 src_size", dma + 0x410);
	sbase = dpu_rd("dma+0x400 base", dma + 0x440);
	pr_info("recon2: ch%d base %08x src %ux%u offset %u,%u image %ux%u format %u (%s) enable %08x\n",
		ch, base, src & 0x3fff, (src >> 16) & 0x3fff, off & 0x3fff,
		(off >> 16) & 0x3fff, img & 0x3fff, (img >> 16) & 0x3fff,
		(ctrl >> 8) & 0x3f, fmt_name((ctrl >> 8) & 0x3f), en);
	pr_info("recon2: ch%d +0x400 copy: base %08x src %ux%u format %u\n",
		ch, sbase, ssrc & 0x3fff, (ssrc >> 16) & 0x3fff,
		(sctrl >> 8) & 0x3f);
}

/* Read only, and no prerequisites. */
static int cmd_recon2(void)
{
	static const u16 extra[] = { 0x104, 0x11c, 0x120 };
	struct owners o;
	int i, ret, pwin = -1, pch = -1, win = -1, ch = -1;
	u32 v, fmt = 4;

	ret = read_owners(&o);
	if (ret)
		return ret;
	for (i = 0; i < ARRAY_SIZE(extra); i++)
		dpu_rd("DECON0 owner (other)", DECON0_BASE + extra[i]);
	for (i = 0; i < 8; i++)
		pr_info("recon2: channel %d owner %u %s\n", i, owner(o.ch, i),
			owner_name(owner(o.ch, i)));
	for (i = 0; i < 16; i++)
		pr_info("recon2: window %d owner %u %s\n", i,
			owner(o.win[i / 8], i), owner_name(owner(o.win[i / 8], i)));

	for (i = 0; i < 16; i++) {
		u32 start, end;

		v = dpu_rd("DECON0 wincon", WINCON0_BASE + 0x1000 * i);
		if (!(v & BIT(0)))
			continue;
		start = dpu_rd("win start", WIN_BASE + 0x1000 * i + 0xc);
		end = dpu_rd("win end", WIN_BASE + 0x1000 * i + 0x10);
		pr_info("recon2: DECON0 window %d ON, channel %u, %u,%u to %u,%u%s\n",
			i, (v >> 4) & 0xf, start & 0x3fff,
			(start >> 16) & 0x3fff, end & 0x3fff,
			(end >> 16) & 0x3fff, v & BIT(1) ? " (colour map)" : "");
		if (pwin < 0 && !(v & BIT(1))) {
			pwin = i;
			pch = (v >> 4) & 0xf;
		}
	}
	if (pch >= DPP_CHANNELS)
		pr_info("recon2: panel channel %d is not in DPUF0, not read\n",
			pch);
	else if (pch >= 0)
		recon_channel(pch, "panel");
	if (pch != 2)
		recon_channel(2, "t2s DP channel");
	dpu_rd("DECON2 global_con", DECON2_BASE + D_GLOBAL_CON);
	dpu_rd("DPIF_SEL2", DPIF_SEL2);

	if (pch < 0 || pch >= DPP_CHANNELS) {
		pr_info("recon2: GATE FAIL: no usable panel window/channel found\n");
		return 0;
	}
	v = readl(dpu_ptr(DPP_DMA_BASE + 0x1000 * pch + 0x8));
	fmt = (v >> 8) & 0x3f;
	if (fmt < 4)
		fmt += 4;	/* the X variant */
	/* first choice as t2s (window 0, channel 2), else window 4 */
	for (i = 0; i < 2 && win < 0; i++) {
		int w = i ? 4 : 0;
		u32 own = owner(o.win[w / 8], w);

		if (w != pwin && (own == 7 || own == 2))
			win = w;
	}
	if (pch != 2 && (owner(o.ch, 2) == 7 || owner(o.ch, 2) == 2))
		ch = 2;
	v = readl(dpu_ptr(DPP_DMA_BASE + 0x1000 * pch + 0x40));
	pr_info("recon2: panel window %d channel %d base %08x (want %08x) src %08x (want %08x): %s\n",
		pwin, pch, v, SPLASH_BASE,
		readl(dpu_ptr(DPP_DMA_BASE + 0x1000 * pch + 0x10)), PANEL_SRC,
		v == SPLASH_BASE &&
		readl(dpu_ptr(DPP_DMA_BASE + 0x1000 * pch + 0x10)) == PANEL_SRC ?
		"match" : "MISMATCH, stop and check");
	if (win < 0 || ch < 0 || fmt > 7)
		pr_info("recon2: no default choice (window %d channel %d format %u), decide by hand\n",
			win, ch, fmt);
	else
		pr_info("recon2: suggested: decon fb %x %x %x %x\n", win, ch, fmt,
			148500);
	return 0;
}

/*
 * The gate: refuse a window or channel that DECON0 owns or is showing.
 * win/ch < 0 (decon bg): read and log only.
 */
static int panel_gate(int win, int ch)
{
	struct owners o;
	bool bad = false;
	int i, ret = read_owners(&o);

	if (ret)
		return ret;
	if (win < 0)
		return 0;
	if (!owner(o.win[win / 8], win)) {
		pr_err("decon: GATE: window %d is owned by DECON0 (live panel)\n",
		       win);
		bad = true;
	}
	if (!owner(o.ch, ch)) {
		pr_err("decon: GATE: channel %d is owned by DECON0 (live panel)\n",
		       ch);
		bad = true;
	}
	for (i = 0; i < 16; i++) {
		u32 v = dpu_rd("DECON0 wincon", WINCON0_BASE + 0x1000 * i);

		if ((v & BIT(0)) && (i == win || ((v >> 4) & 0xf) == ch)) {
			pr_err("decon: GATE: DECON0 window %d is on with wincon %08x\n",
			       i, v);
			bad = true;
		}
	}
	if (bad && !force) {
		pr_err("decon: refused, nothing written (module param force=1 overrides)\n");
		return -EBUSY;
	}
	if (bad)
		pr_warn("decon: force=1, going on although the gate failed\n");
	return 0;
}

/* Stop DECON2 only. 0 when RUN is off. */
static int decon_stop(void)
{
	int ret;

	/* vendor decon_reg_stop_perframe(): EN_F only, the frame completes */
	if (stop_mode == 1) {
		dpu_strobe(DECON2_BASE + D_GLOBAL_CON, D_EN_F, 0);
		dpu_strobe(DECON2_BASE + D_SHD_REQ, D_SHD_GLOBAL, D_SHD_GLOBAL);
		if (!dpu_wait(DECON2_BASE + D_GLOBAL_CON, D_RUN, 0, 100)) {
			pr_info("decon: DECON2 stopped (per frame)\n");
			return 0;
		}
		pr_warn("decon: per-frame stop timed out, instant off\n");
	}
	dpu_strobe(DECON2_BASE + D_GLOBAL_CON, D_EN_F | D_EN, 0);
	dpu_strobe(DECON2_BASE + D_SHD_REQ, D_SHD_GLOBAL, D_SHD_GLOBAL);
	ret = dpu_wait(DECON2_BASE + D_GLOBAL_CON, D_RUN, 0, 100);
	if (ret)
		pr_err("decon: TIMEOUT: DECON2 still running, GLOBAL_CON=%08x; nothing else touched\n",
		       readl(dpu_ptr(DECON2_BASE + D_GLOBAL_CON)));
	else
		pr_info("decon: DECON2 stopped\n");
	return ret;
}

/* Stop DECON2, then the SST1 stream it fed. */
static int decon_shutdown(void)
{
	int ret;

	audio_kill();
	if (done(DONE_DECON)) {
		ret = decon_stop();
		if (ret)
			return ret;
	}
	if (done(DONE_STREAM)) {
		if (stop_mode == 1) {
			/* vendor: LH off after RUN off, then VIDEO_EN only */
			int i;

			raw_link(SYS_SW_FUNC_SST1, SST_LH_PWR_ON, 0);
			for (i = 0; i < 20000 && (readl(dp.link + SYS_SW_FUNC_SST1) &
						  SST_LH_PWR_ON_STATUS); i++)
				udelay(1);
			pr_info("decon: LH_PWR_ON status=%d after off, %d us\n",
				!!(readl(dp.link + SYS_SW_FUNC_SST1) &
				   SST_LH_PWR_ON_STATUS), i);
			raw_link(SST1_VIDEO_ENABLE, BIT(0), 0);
			msleep(20);
		} else {
			raw_link(SST1_VIDEO_ENABLE, BIT(0), 0);
			msleep(20);
			raw_link(MST_STREAM_1_ENABLE, BIT(0), 0);
			raw_link(SYS_SW_FUNC_SST1, SST_LH_PWR_ON, 0);
		}
		clear_bit(DONE_STREAM, &dp.done);
		pr_info("decon: stream stopped\n");
	}
	/* vendor decon_reg_stop(): reset after a clean stop */
	if (stop_mode == 1 && done(DONE_DECON)) {
		u32 con = DECON2_BASE + D_GLOBAL_CON;

		dpu_strobe(con, D_SRESET, D_SRESET);
		if (dpu_wait(con, D_SRESET, 0, 20))
			pr_err("decon: DECON2 SRESET after stop did not clear\n");
	}
	return 0;
}

static void undo_to(int mark)
{
	int i;

	for (i = dp.nundo - 1; i >= mark; i--) {
		struct undo *u = &dp.undo[i];

		if (!u->addr) {
			regmap_update_bits(dp.pmu, u->phys, u->mask, u->old);
			pr_info("restore: PMU %03x bits %08x -> %08x\n",
				u->phys, u->mask, u->old & u->mask);
			continue;
		}
		wr_raw(u->addr, u->phys, 0, u->mask, u->old);
	}
	pr_info("restore: %d register writes undone\n", dp.nundo - mark);
	dp.nundo = mark;
}

static void ram_free(void);

static int cmd_decon_off(void)
{
	int ret;

	if (!done(DONE_DECON) && !done(DONE_STREAM))
		return 0;
	ret = decon_shutdown();
	if (ret)
		return ret;
	undo_to(dp.decon_mark);
	clear_bit(DONE_DECON, &dp.done);
	ram_free();
	return 0;
}

/* MST_STREAM_1_ENABLE set with stop_mode 1; cmd_restore() clears it */
static bool mst_kept;

/* vendor displayport_reg_start(): stream enable, then video enable */
static int decon_video_on(void)
{
	int ret = 0;

	/* stop_mode 1: no undo entry, so that a decon stop leaves it set */
	if (stop_mode == 1) {
		raw_link(MST_STREAM_1_ENABLE, BIT(0), BIT(0));
		mst_kept = true;
	} else {
		/* left set by stop_mode 1: clear, so the undo entry records 0 */
		if (mst_kept) {
			raw_link(MST_STREAM_1_ENABLE, BIT(0), 0);
			mst_kept = false;
		}
		ret = set_link(MST_STREAM_1_ENABLE, BIT(0), BIT(0));
	}
	ret |= set_link(SST1_VIDEO_ENABLE, BIT(0), BIT(0));
	return ret ? -ENOSPC : 0;
}

/* vendor displayport_reg_lh_p_ch_power(1) */
static int decon_lh_on(void)
{
	int i;

	if (set_link(SYS_SW_FUNC_SST1, SST_LH_PWR_ON, SST_LH_PWR_ON))
		return -ENOSPC;
	for (i = 0; i < 20000 && !(readl(dp.link + SYS_SW_FUNC_SST1) &
				   SST_LH_PWR_ON_STATUS); i++)
		udelay(1);
	pr_info("decon: LH_PWR_ON status=%d after %d us; VIDEO_CONTROL=%08x BIST_CONTROL=%08x (bits 9:8 and 3 must be 0)\n",
		!!(readl(dp.link + SYS_SW_FUNC_SST1) & SST_LH_PWR_ON_STATUS), i,
		readl(dp.link + SST1_VIDEO_CONTROL),
		readl(dp.link + SST1_BIST_CONTROL));
	return 0;
}

/*
 * SST1 1080p from DECON: cmd_bist without any BIST or STRM_VALID bit.
 * Configuration only: decon_video_on() and decon_lh_on() start it.
 */
static int decon_stream_config(u32 khz)
{
	struct dp_mode m = modes[0];
	u32 ls_khz = dp.link_rate == 0x0a ? 270000 : 162000;
	int ret;

	m.khz = khz;
	set_bit(DONE_STREAM, &dp.done);
	ret = set_link(SST1_VIDEO_CONTROL, STRM_VALID_FORCE | STRM_VALID_CTRL, 0);
	ret |= set_link(SST1_BIST_CONTROL, BIST_EN, 0);
	ret |= sst1_video_config(&m, ls_khz, dp.link_lanes);
	return ret ? -ENOSPC : 0;
}

/* t2s_android_decon2 without 0x000, 0x020, 0x060-0x068, 0x100-0x120, 0x2b0, 0x570 */
static const struct { u16 off; u32 val; } decon2_init[] = {
	{ 0x030, 0x00003070 }, { 0x03c, 0x00000070 }, { 0x200, 0x00000008 },
	{ 0x210, 0x00000111 }, { 0x220, SIZE_1080P }, { 0x290, SIZE_1080P },
	{ 0x29c, 0x00000005 }, { 0x300, 0x00000001 }, { 0x340, 0x00000004 },
	{ 0x400, 0x00000111 }, { 0x404, 0x00000044 }, { 0x410, 0x10000000 },
	{ 0x414, 0x10000000 }, { 0x418, 0x13000001 }, { 0x41c, 0x10000000 },
	{ 0x420, 0x10000000 }, { 0x424, 0x10000000 }, { 0x428, 0x10000000 },
	{ 0x42c, 0x13000001 }, { 0x430, 0x10000000 }, { 0x434, 0x10000000 },
	{ 0x438, 0x10000000 }, { 0x43c, 0x10000000 }, { 0x440, 0x10000000 },
	{ 0x444, 0x10000000 }, { 0x448, 0x10000000 }, { 0x44c, 0x10000000 },
	{ 0x450, 0x00130010 }, { 0x470, 0x00130000 }, { 0x4b0, 0x10100000 },
	{ 0x4b4, 0x00000013 }, { 0x4d0, 0x101f1010 }, { 0x4d4, 0x00001010 },
	{ 0x4f0, 0x10000000 }, { 0x4f4, 0x00000110 }, { 0x4f8, 0x10000000 },
	{ 0x4fc, 0x00000100 }, { 0x500, 0x10000000 }, { 0x504, 0x00000100 },
	{ 0x510, 0x10000000 }, { 0x520, 0x00010001 }, { 0x524, 0x00000010 },
	{ 0x640, 0x00000033 }, { 0x650, 0x001993f0 },
};

/* Stop, soft reset and reprogram DECON2 with every window off. */
static int decon_init(u32 rgb)
{
	u32 con = DECON2_BASE + D_GLOBAL_CON;
	int i, ret;

	ret = decon_stop();
	if (ret)
		return ret;
	if (dpu_wait(DECON2_BASE + D_SHD_REQ, ~0u, 0, 50))
		pr_info("decon: SHD_REQ still %08x before reset\n",
			readl(dpu_ptr(DECON2_BASE + D_SHD_REQ)));
	dpu_strobe(con, D_SRESET, D_SRESET);
	ret = dpu_wait(con, D_SRESET, 0, 20);
	if (ret) {
		pr_err("decon: DECON2 SRESET did not clear\n");
		return ret;
	}
	for (i = 0; i < ARRAY_SIZE(decon2_init); i++) {
		ret = dpu_set(DECON2_BASE + decon2_init[i].off, ~0u,
			      decon2_init[i].val);
		if (ret)
			return ret;
	}
	ret = dpu_set(con, D_OPMODE_CMD | D_TEN_BPC | D_EN_F | D_EN, 0);
	ret |= dpu_set(DECON2_BASE + D_TRIG_CON, BIT(0), 0);
	/* 8 bit per channel in, 10 bit fields: A=0xff, R / G, B */
	ret |= dpu_set(DECON2_BASE + D_BG_COLOR0, ~0u,
		       0xffu << 16 | ((rgb >> 16) & 0xff) << 2);
	ret |= dpu_set(DECON2_BASE + D_BG_COLOR1, ~0u,
		       ((rgb >> 8) & 0xff) << 18 | (rgb & 0xff) << 2);
	for (i = 0; i < 16; i++)
		if (dpu_rd("DECON2 wincon", WINCON2_BASE + 0x1000 * i) & BIT(0))
			ret |= dpu_set(WINCON2_BASE + 0x1000 * i, BIT(0), 0);
	if (ret)
		return -ENOSPC;
	dpu_strobe(DECON2_BASE + D_INT_PEND, BIT(13) | BIT(12) | BIT(4),
		   BIT(13) | BIT(12) | BIT(4));
	dpu_strobe(DECON2_BASE + D_INT_PEND_EXTRA, BIT(24) | 0x30,
		   BIT(24) | 0x30);
	return 0;
}

/* DPP channel and window: t2s's DPP2 and window slot 0. */
static int decon_plane(const struct plane *pl)
{
	int win = pl->win, ch = pl->ch;
	u32 fmt = pl->fmt;
	u32 src = pl->src_h << 16 | pl->stride;
	u32 size = pl->h << 16 | pl->w;
	u32 x = (SCR_W - pl->w) / 2, y = (SCR_H - pl->h) / 2;
	u32 start = y << 16 | x;
	u32 end = (y + pl->h - 1) << 16 | (x + pl->w - 1);
	u32 dma = DPP_DMA_BASE + 0x1000 * ch, dpp = DPP_BASE + 0x1000 * ch;
	u32 wreg = WIN_BASE + 0x1000 * win;
	u32 ctrl = 0xff400400 & ~(0x3fu << 8);
	const struct { u32 addr, val; } regs[] = {
		{ dma + 0x000, 0x40000004 },
		{ dma + 0x008, ctrl | fmt << 8 },
		{ dma + 0x010, src },
		{ dma + 0x014, 0 },
		{ dma + 0x018, size },
		{ dma + 0x040, pl->base },
		{ dma + 0x044, pl->base },
		{ dma + 0x070, 0x00143bb1 },
		{ dma + 0x100, 0x0407e411 },
		{ dma + 0x110, 0x00003333 },
		{ dma + 0x130, 0x44444444 },
		{ dma + 0x134, 0x44444444 },
		{ dma + 0x184, 0x00000020 },
		{ dma + 0x200, 0x00000001 },
		{ dma + 0x204, 0x00000001 },
		{ dma + 0x400, 0x40000000 },
		{ dma + 0x408, ctrl | fmt << 8 },
		{ dma + 0x410, src },
		{ dma + 0x414, 0 },
		{ dma + 0x418, size },
		{ dma + 0x440, pl->base },
		{ dma + 0x444, pl->base },
		{ dma + 0x470, 0x00143bb1 },
		{ dma + 0x500, 0x0407e411 },
		{ dma + 0x510, 0x00003333 },
		{ dma + 0x530, 0x44444444 },
		{ dma + 0x534, 0x44444444 },
		{ dma + 0x584, 0x00000020 },
		{ dma + 0x600, 0x00000001 },
		{ dpp + 0x010, 0x00000001 },
		{ dpp + 0x020, 0x00000001 },
		{ dpp + 0x034, 0x00000001 },
		{ dpp + 0x038, 0x00000080 },
		{ dpp + 0x03c, size },
		{ dpp + 0x138, 0x00000080 },
		{ dpp + 0x13c, size },
		{ wreg + 0x000, 0x00000001 },
		{ wreg + 0x004, 0x00ff0d02 },
		{ wreg + 0x008, 0x060b060b },
		{ wreg + 0x00c, start },
		{ wreg + 0x010, end },
		{ WINCON2_BASE + 0x1000 * win, ch << 4 | 1 },
		/* clear IRQ status, IRQ enable as t2s */
		{ dma + 0x004, 0x07fb0001 },
	};
	int i, ret;

	/* first touch of each page, so a hang names itself */
	dpu_rd("window func_con_0", wreg + 0x4);
	dpu_rd("dma enable", dma);
	dpu_rd("dpp swrst", dpp + 0x4);

	/* IDMA soft reset and DPP soft reset, this channel only */
	dpu_strobe(dma, BIT(8), BIT(8));
	ret = dpu_wait(dma, BIT(8), 0, 20);
	if (ret) {
		pr_err("decon: IDMA%d reset did not clear\n", ch);
		return ret;
	}
	dpu_strobe(dpp + 0x4, BIT(0), BIT(0));
	ret = dpu_wait(dpp + 0x4, BIT(0), 0, 20);
	if (ret) {
		pr_err("decon: DPP%d reset did not clear\n", ch);
		return ret;
	}
	for (i = 0; i < ARRAY_SIZE(regs); i++) {
		ret = dpu_set(regs[i].addr, ~0u, regs[i].val);
		if (ret)
			return ret;
	}
	dpu_strobe(DECON2_BASE + D_SHD_REQ, BIT(win), BIT(win));
	return 0;
}

struct bit_name {
	u32 bit;
	const char *name;
};

/* vendor regs-decon.h, regs-displayport.h, regs-dpp.h */
static const struct bit_name decon_pend[] = {
	{ BIT(12), "frame start" }, { BIT(13), "frame done" },
	{ BIT(4), "extra" }, { }
};

static const struct bit_name decon_pend_extra[] = {
	{ BIT(4), "RESOURCE CONFLICT" }, { BIT(0), "TIMEOUT" },
	{ BIT(24), "unmask start" }, { }
};

static const struct bit_name sst1_int0[] = {
	{ BIT(7), "vsync" }, { BIT(8), "MAPI FIFO UNDERFLOW" },
	{ BIT(9), "VSC SDP TX incomplete" }, { BIT(10), "FAIL SAFE" }, { }
};

static const struct bit_name sst1_int1[] = {
	{ BIT(6), "AFIFO OVERFLOW" }, { BIT(7), "AFIFO UNDERFLOW" }, { }
};

static const struct bit_name dma_irq[] = {
	{ BIT(16), "frame done" }, { BIT(17), "DEADLOCK" },
	{ BIT(19), "READ SLAVE ERROR" }, { BIT(20), "inst off done" },
	{ BIT(21), "CONFIG ERROR" }, { BIT(22), "recovery trigger" },
	{ BIT(23), "FBC ERROR" }, { BIT(24), "MO CONFLICT" },
	{ BIT(25), "LB CONFLICT" }, { BIT(26), "AXI ADDRESS ERROR" }, { }
};

#define DMA_IRQ_PEND		GENMASK(26, 16)

static void name_bits(const char *what, u32 v, const struct bit_name *n)
{
	for (; n->name; n++)
		if (v & n->bit)
			pr_info("decon: %s: %s\n", what, n->name);
}

/* Read a write-1-to-clear register, name the bits, clear them. */
static void decon_pending(const char *what, u32 phys, const struct bit_name *n)
{
	u32 v = dpu_rd(what, phys);

	name_bits(what, v, n);
	if (v)
		dpu_strobe(phys, ~0u, v);
}

static void sst1_pending(const char *what, u32 off, const struct bit_name *n)
{
	u32 v = rd_announce(what, dp.link, DP_LINK_BASE, off);

	name_bits(what, v, n);
	if (v)
		raw_link(off, ~0u, v);
}

/* Frame rate since the last call (or since start). */
static void decon_fps(void)
{
	u32 frames = readl(dpu_ptr(DECON2_BASE + D_FRAME_COUNT));
	u64 now = ktime_get_ns();
	u32 delta = frames - dp.stat_frames;
	u64 us = div_u64(now - dp.stat_ns, NSEC_PER_USEC);
	u64 mfps = us ? div64_u64((u64)delta * 1000000000ULL, us) : 0;
	u32 frac;

	mfps = div_u64_rem(mfps, 1000, &frac);
	pr_info("decon: %llu.%03u fps (%u frames in %llu us since the last report)\n",
		mfps, frac, delta, us);
	dp.stat_frames = frames;
	dp.stat_ns = now;
}

/* Latched error bits are cleared, so each report covers one interval. */
static void decon_report(void)
{
	u32 con = dpu_rd("DECON2 global_con", DECON2_BASE + D_GLOBAL_CON);

	dpu_rd("DECON2 shd_req", DECON2_BASE + D_SHD_REQ);
	pr_info("decon: DECON2 RUN=%d\n", !!(con & D_RUN));
	dpu_rd("DECON2 frame count", DECON2_BASE + D_FRAME_COUNT);
	dpu_rd("DECON2 outfifo level", DECON2_BASE + D_OF_LEVEL);
	decon_pending("DECON2 int pend", DECON2_BASE + D_INT_PEND, decon_pend);
	decon_pending("DECON2 int pend extra",
		      DECON2_BASE + D_INT_PEND_EXTRA, decon_pend_extra);
	dpu_rd("DECON2 data path", DECON2_BASE + 0x200);
	rd_announce("sst1 int mon", dp.link, DP_LINK_BASE, 0x5020);
	sst1_pending("sst1 int0", 0x5024, sst1_int0);
	sst1_pending("sst1 int1", 0x5028, sst1_int1);
	rd_announce("sst1 mvid mon", dp.link, DP_LINK_BASE, SST1_MVID_MON);
	if (dp.dch >= 0) {
		u32 dma = DPP_DMA_BASE + 0x1000 * dp.dch;
		u32 irq, err;

		dpu_rd("DECON2 wincon", WINCON2_BASE + 0x1000 * dp.dwin);
		dpu_rd("dma in_ctrl_0", dma + 0x008);
		dpu_rd("dma src_size", dma + 0x010);
		dpu_rd("dma+0x400 src_size", dma + 0x410);
		dpu_rd("dma base", dma + 0x040);
		dpu_rd("dma+0x400 base", dma + 0x440);
		dpu_rd("dpp img_size", DPP_BASE + 0x1000 * dp.dch + 0x3c);
		irq = dpu_rd("dma irq", dma + 0x004);
		name_bits("dma irq", irq, dma_irq);
		if (irq & DMA_IRQ_PEND)
			dpu_strobe(dma + 0x004, ~0u, irq);
		err = dpu_rd("dma cfg err", dma + 0x740);
		if (err)
			pr_info("decon: dma CONFIG ERROR bits %06x (0/1 src w/h, 2/3 img w/h, 6 base, 11 stride, 15 format)\n",
				err);
	}
}

static int cmd_decon_stat(void)
{
	u8 st[6];

	if (!done(DONE_DECON))
		return -EPERM;
	decon_fps();
	decon_report();
	if (!dpcd_rd(0x200, st, sizeof(st)))
		pr_info("decon: sink DPCD 200-205 = %6ph (stream in sync: %d)\n",
			st, st[5] & 1);
	return 0;
}

/* @underflow: the stream started but the SST1 FIFO keeps underflowing. */
static int decon_start_once(const struct plane *pl, u32 rgb, u32 khz,
			    const char *what, bool *underflow)
{
	int win = pl ? pl->win : -1, ch = pl ? pl->ch : -1;
	u32 ls_khz = dp.link_rate == 0x0a ? 270000 : 162000;
	int late = vid_late;	/* writable while we run */
	bool stream = !(skip & 2);
	int ret;

	if (!done(DONE_TRAIN))
		return -EPERM;
	if (done(DONE_BIST)) {
		pr_err("decon: run bistoff first\n");
		return -EBUSY;
	}
	if (done(DONE_DECON) || done(DONE_STREAM)) {
		pr_err("decon: already up, run decon off first\n");
		return -EBUSY;
	}
	if (khz < 100000 || khz > 170000)
		return -EINVAL;
	if ((u64)khz * 3 > (u64)dp.link_lanes * ls_khz) {
		pr_err("decon: %u kHz needs more than %u lanes at 0x%02x\n",
		       khz, dp.link_lanes, dp.link_rate);
		return -ENOSPC;
	}
	if (ARRAY_SIZE(dp.undo) - dp.nundo < DECON_UNDO_ROOM)
		return -ENOSPC;
	ret = panel_gate(win, ch);
	if (ret)
		return ret;
	dpu_rd("DECON2 global_con before", DECON2_BASE + D_GLOBAL_CON);

	dp.decon_mark = dp.nundo;
	dp.dch = ch;
	dp.dwin = win;
	if (pl) {
		dp.dsrc = pl->src_h << 16 | pl->stride;
		dp.dw = pl->w;
		dp.dh = pl->h;
	}
	/* route: DPIF_SEL(2) = DP; DATA_PATH_CON is in decon2_init */
	dpu_rd("DPIF_SEL2", DPIF_SEL2);
	set_bit(DONE_DECON, &dp.done);
	ret = (skip & 1) ? 0 : dpu_set(DPIF_SEL2, 0x7, 2);
	if (ret)
		goto fail;
	ret = stream ? decon_stream_config(khz) : 0;
	if (ret)
		goto fail;
	/* without DECON2 there is no RUN to wait for */
	if (skip & 4)
		late = 0;
	pr_info("decon: start vid_late=%d stop_mode=%d\n", late, stop_mode);
	if (stream && (!late || late == 3)) {
		ret = decon_video_on();
		if (!ret && !late)
			ret = decon_lh_on();
		if (ret)
			goto fail;
	}
	if (skip & 4) {
		pr_info("decon: skip=%d, DECON2 not touched\n", skip);
		return 0;
	}
	ret = decon_init(rgb);
	if (ret)
		goto fail;
	if (ch >= 0) {
		ret = decon_plane(pl);
		if (ret)
			goto fail;
	}
	/* vendor decon_reg_start(), video mode: no trigger */
	if (stream && (late == 1 || late == 3)) {
		ret = decon_lh_on();
		if (ret)
			goto fail;
	}
	ret = dpu_set(DECON2_BASE + D_GLOBAL_CON, D_EN_F | D_EN, D_EN_F | D_EN);
	if (ret)
		goto fail;
	dpu_strobe(DECON2_BASE + D_SHD_REQ, D_SHD_GLOBAL, D_SHD_GLOBAL);
	ret = dpu_wait(DECON2_BASE + D_GLOBAL_CON, D_RUN, D_RUN, 100);
	if (ret)
		pr_err("decon: DECON2 did not reach RUN\n");
	if (!ret && stream && late && late != 3) {
		ret = decon_video_on();
		if (!ret && late != 1)
			ret = decon_lh_on();
		if (ret)
			goto fail;
	}
	dp.stat_frames = readl(dpu_ptr(DECON2_BASE + D_FRAME_COUNT));
	dp.stat_ns = ktime_get_ns();
	if (!ret && stream) {
		/* drop what latched during the start, then watch 3 frames */
		u32 v = readl(dp.link + 0x5024);

		pr_info("decon: sst1 int0 during start %08x (underflow %d)\n",
			v, !!(v & BIT(8)));
		writel(BIT(8), dp.link + 0x5024);
		msleep(50);
		if (readl(dp.link + 0x5024) & BIT(8)) {
			pr_warn("decon: FIFO underflow persists\n");
			*underflow = true;
		}
	}
	msleep(50);
	decon_report();
	{
		u8 st[6];

		if (!dpcd_rd(0x200, st, sizeof(st)))
			pr_info("decon: sink DPCD 200-205 = %6ph (stream in sync: %d)\n",
				st, st[5] & 1);
	}
	if (!ret)
		pr_info("decon: running, %u kHz, %s\n", khz, what);
	return ret;
fail:
	pr_err("decon: failed %d; run decon off\n", ret);
	return ret;
}

/*
 * pl NULL: background colour only (decon bg). A start with a persisting
 * underflow shows a shifted picture, and a stop and start usually cures it.
 */
static int decon_start(const struct plane *pl, u32 rgb, u32 khz,
		       const char *what)
{
	int retries = clamp(start_retries, 0, 2);
	int n, ret;

	for (n = 0; ; n++) {
		bool underflow = false;

		ret = decon_start_once(pl, rgb, khz, what, &underflow);
		if (ret || !underflow || !retries)
			return ret;
		if (n >= retries) {
			pr_err("decon: underflow persists after %d retries; run decon off\n",
			       n);
			return -EIO;
		}
		pr_info("decon: start retry %d\n", n + 1);
		/* cmd_decon_off() without ram_free(): @pl may point there */
		ret = decon_shutdown();
		if (ret)
			return ret;
		undo_to(dp.decon_mark);
		clear_bit(DONE_DECON, &dp.done);
	}
}

/*
 * The DMA will read stride_px * 4 bytes per line from base. Only the range
 * is checked: what lives there (kernel, firmware, protected memory) is not.
 */
static int plane_check(u32 base, u32 stride, u32 w, u32 h)
{
	u64 last;

	if (w < 16 || h < 16 || w > stride || stride > 0x3fff) {
		pr_err("decon: bad geometry %ux%u stride %u\n", w, h, stride);
		return -EINVAL;
	}
	last = (u64)base + ((u64)(h - 1) * stride + w) * 4 - 1;
	if (base < DRAM_BASE || base & 0xf || last > U32_MAX) {
		pr_err("decon: base %08x refused (16-byte aligned, %08x or above, end below 4 GiB)\n",
		       base, DRAM_BASE);
		return -EINVAL;
	}
	pr_warn("decon: DMA WILL READ %08x-%08x (%ux%u, stride %u px)\n",
		base, (u32)last, w, h, stride);
	return 0;
}

/* Source geometry to a plane: top left of the buffer, clipped to the screen. */
static int plane_start(int win, int ch, u32 fmt, u32 base, u32 width,
		       u32 height, u32 stride, u32 rgb, u32 khz,
		       const char *what)
{
	struct plane pl = {
		.win = win, .ch = ch, .fmt = fmt, .base = base,
		.stride = stride, .src_h = height,
		.w = min(width, SCR_W), .h = min(height, SCR_H),
	};
	int ret;

	if (width > stride || height > 0x3fff)
		return -EINVAL;
	ret = plane_check(base, stride, pl.w, pl.h);
	if (ret)
		return ret;
	return decon_start(&pl, rgb, khz, what);
}

/* [win] [ch] [fmt] [khz] with slice 1's defaults */
struct plane_opts {
	u32 win, ch, fmt, khz;
};

static int plane_opts(struct plane_opts *o, int argc, const u32 *argv)
{
	*o = (struct plane_opts){ 0, 2, 4, 148500 };	/* XRGB8888 */
	if (argc > 0)
		o->win = argv[0];
	if (argc > 1)
		o->ch = argv[1];
	if (argc > 2)
		o->fmt = argv[2];
	if (argc > 3)
		o->khz = argv[3];
	if (argc > 4 || o->win > 15 || o->ch >= DPP_CHANNELS || o->fmt > 7)
		return -EINVAL;
	return 0;
}

/* Only after DECON2 has stopped, or before the DMA was ever programmed. */
static void ram_free(void)
{
	if (!dp.ram)
		return;
	dma_unmap_page(&dp.pdev->dev, dp.ram_dma, dp.ram_size, DMA_TO_DEVICE);
	__free_pages(dp.ram, get_order(dp.ram_size));
	dp.ram = NULL;
	pr_info("decon: ram buffer freed\n");
}

/* Quadrants red, green / blue, white; yellow border; black diagonal. XRGB. */
static void ram_pattern(u32 *fb, u32 w, u32 h)
{
	u32 x, y;

	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++) {
			u32 c = y < h / 2 ? (x < w / 2 ? 0xff0000 : 0x00ff00) :
					    (x < w / 2 ? 0x0000ff : 0xffffff);

			if (x == y * w / h)
				c = 0;
			if (!x || !y || x == w - 1 || y == h - 1)
				c = 0xffff00;
			/* opaque, in case the blend looks at the X byte */
			fb[y * w + x] = c | 0xff000000;
		}
}

/*
 * The buffer is filled through the cached linear map and then handed over with
 * the streaming DMA API: p3s_dp's platform device is not DMA coherent, so
 * dma_map_page() cleans the lines to the point of coherency, which is what the
 * DPU (no snooping, no SysMMU) reads. Nothing writes the buffer afterwards.
 */
static int decon_ram(u32 w, u32 h)
{
	struct device *dev = &dp.pdev->dev;
	struct page *page;
	dma_addr_t dma;
	unsigned int order;
	size_t size;
	int ret;

	if (done(DONE_DECON) || done(DONE_STREAM) || dp.ram) {
		pr_err("decon: already up, run decon off first\n");
		return -EBUSY;
	}
	if (!done(DONE_TRAIN))
		return -EPERM;
	if (w < 16 || h < 16 || w > 0x3fff || h > 0x3fff)
		return -EINVAL;
	size = (size_t)w * h * 4;
	if (get_order(size) > MAX_PAGE_ORDER) {
		pr_err("decon: %zu bytes is more than the page allocator gives (%lu)\n",
		       size, PAGE_SIZE << MAX_PAGE_ORDER);
		return -EINVAL;
	}
	order = get_order(size);
	ret = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(32));
	if (ret)
		return ret;
	if (dev_is_dma_coherent(dev)) {
		pr_err("decon: device is marked coherent, the cache would not be cleaned\n");
		return -EIO;
	}
	page = alloc_pages(GFP_KERNEL | GFP_DMA32 | __GFP_NOWARN, order);
	if (!page)
		return -ENOMEM;
	memset(page_address(page), 0, PAGE_SIZE << order);
	ram_pattern(page_address(page), w, h);
	dma = dma_map_page(dev, page, 0, size, DMA_TO_DEVICE);
	if (dma_mapping_error(dev, dma)) {
		__free_pages(page, order);
		return -EIO;
	}
	dp.ram = page;
	dp.ram_dma = dma;
	dp.ram_size = size;
	if (dma != page_to_phys(page)) {
		pr_err("decon: DMA address %pad is not the physical address (bounced?)\n",
		       &dma);
		ram_free();
		return -EIO;
	}
	pr_info("decon: ram buffer %ux%u at %pad, %zu bytes, order %u, cache cleaned (non-coherent map)\n",
		w, h, &dma, size, order);
	ret = plane_start(0, 2, 4, (u32)dma, w, h, w, PLANE_BG, 148500,
			  "ram pattern");
	/* free now unless DECON2 may have been pointed at it */
	if (!done(DONE_DECON))
		ram_free();
	return ret;
}

/*
 * Per-flip path of t2s_dp_ext_set_fb(): shadow base and SRC_SIZE, then the
 * window's shadow request only. Writing the current registers with the global
 * request stalls the DPP refetch there.
 */
static int decon_flip(u32 base)
{
	u32 dma, req;
	int ret;

	if (!done(DONE_DECON) || dp.dch < 0 ||
	    !(readl(dpu_ptr(DECON2_BASE + D_GLOBAL_CON)) & D_RUN)) {
		pr_err("decon: flip needs a running plane\n");
		return -EPERM;
	}
	ret = plane_check(base, dp.dsrc & 0x3fff, dp.dw, dp.dh);
	if (ret)
		return ret;
	dma = DPP_DMA_BASE + 0x1000 * dp.dch;
	req = DECON2_BASE + D_SHD_REQ;
	ret = dpu_set(dma + 0x440, ~0u, base);
	ret |= dpu_set(dma + 0x444, ~0u, base);
	ret |= dpu_set(dma + 0x410, ~0u, dp.dsrc);
	if (ret)
		return -ENOSPC;
	dpu_strobe(req, BIT(dp.dwin), BIT(dp.dwin));
	ret = dpu_wait(req, BIT(dp.dwin), 0, 50);
	if (ret)
		pr_err("decon: window %d shadow request not taken\n", dp.dwin);
	dpu_rd("dma base", dma + 0x040);
	dpu_rd("dma+0x400 base", dma + 0x440);
	return ret;
}

/*
 * decon bg [rrggbb] [khz]
 * decon fb [window] [channel] [format] [khz]
 * decon fbat <base> <width> <height> <stride_px> [window channel format khz]
 * decon ram [width height]
 * decon flip <base>
 * decon off | stat
 * All numbers hex; 148500 kHz is 24414.
 */
static int cmd_decon(const char *sub, int argc, const u32 *argv)
{
	struct plane_opts o;

	if (!strcmp(sub, "off") && !argc)
		return cmd_decon_off();
	if (!strcmp(sub, "stat") && !argc)
		return cmd_decon_stat();
	if (!strcmp(sub, "bg") && argc <= 2) {
		u32 rgb = argc ? argv[0] : 0xff8000;	/* orange */
		u32 khz = argc > 1 ? argv[1] : 148500;

		if (rgb > 0xffffff)
			return -EINVAL;
		return decon_start(NULL, rgb, khz, "background only");
	}
	if (!strcmp(sub, "fb") && !plane_opts(&o, argc, argv)) {
		/* the panel buffer: 1440 wide, top 1080 of 3200 lines */
		return plane_start(o.win, o.ch, o.fmt, SPLASH_BASE, PANEL_W,
				   PANEL_H, PANEL_W, 0, o.khz, "splash crop");
	}
	if (!strcmp(sub, "fbat") && argc >= 4 &&
	    !plane_opts(&o, argc - 4, argv + 4))
		return plane_start(o.win, o.ch, o.fmt, argv[0], argv[1],
				   argv[2], argv[3], PLANE_BG, o.khz,
				   "buffer at address");
	if (!strcmp(sub, "ram") && (!argc || argc == 2))
		return decon_ram(argc ? argv[0] : 1024, argc ? argv[1] : 1024);
	if (!strcmp(sub, "flip") && argc == 1)
		return decon_flip(argv[0]);
	return -EINVAL;
}

static int cmd_restore(void)
{
	int i, ret;

	/* DECON2 first: on a timeout leave everything as it is */
	ret = decon_shutdown();
	if (ret) {
		pr_err("restore: DECON2 did not stop, nothing undone\n");
		return ret;
	}
	clear_bit(DONE_DECON, &dp.done);
	ram_free();

	/* while AUX still works: video off, pattern off, sink to sleep */
	video_stop();
	if (mst_kept) {
		raw_link(MST_STREAM_1_ENABLE, BIT(0), 0);
		mst_kept = false;
	}
	if (dp.sink_touched && aux_ready()) {
		u8 v = 0;

		set_link(PCS_CONTROL, PCS_TRAIN_PATTERN | SCRAMBLE_BYPASS, 0);
		if (dpcd_wr(0x102, &v, 1))
			pr_info("restore: DPCD 102 write failed (ignored)\n");
		v = 2;	/* D3 */
		if (dpcd_wr(0x600, &v, 1))
			pr_info("restore: DPCD 600 write failed (ignored)\n");
		dp.sink_touched = false;
	}
	link_down();

	if (dp.gpio_driven) {
		/* both were inputs (externally pulled) before */
		gpiod_direction_input(dp.aux_oe);
		gpiod_direction_input(dp.sbu);
		dp.gpio_driven = false;
		pr_info("restore: GPIOs back to input\n");
	}
	undo_to(0);
	if (done(DONE_CLK)) {
		for (i = 0; i < ARRAY_SIZE(phy_clk_names); i++) {
			clk_disable_unprepare(dp.clks[i]);
			clk_put(dp.clks[i]);
		}
		pr_info("restore: PHY clocks released\n");
	}
	dp.done = 0;
	return 0;
}

/*
 * In-kernel interface (p3s_dp.h) for p3s_dpkms: the debugfs steps above, run
 * in the order proven on the phone.
 */

/*
 * The max77705 driver exports nothing and registers no typec altmode, so its
 * private state is read through this copy of struct max77705_typec in
 * drivers/usb/typec/max77705_typec.c. KEEP IN SYNC; build against the same
 * tree and .config as the running kernel. The two back pointers are checked.
 */
struct max77705_typec_copy {
	struct device *dev;
	struct i2c_client *top;
	struct i2c_client *usbc;
	struct usb_role_switch *sw;
	struct typec_switch *orient_sw;
	struct regulator *vbus;
	struct typec_port *port;
	struct typec_partner *partner;
	struct mutex lock;
	struct dentry *dbg;
	bool vbus_on;
	enum usb_role role;
	enum typec_orientation orient;
	bool orient_synced;
	u8 ccstat, cc0, cc1, pd0, pd1, bc;
	unsigned int irqs;
	struct delayed_work altmode_work;
	u8 altmode_state;
	u32 dp_mode_vdo;
};

/* @irqs, the driver's interrupt count, changes on Type-C events. */
static int typec_read(int *orientation, bool *dp_mode, unsigned int *irqs)
{
	const struct max77705_typec_copy *d;
	struct i2c_client *client;
	struct device_node *np;
	int ret = -ENODEV;

	np = of_find_compatible_node(NULL, NULL, "maxim,max77705-typec");
	if (!np)
		return -ENODEV;
	client = of_find_i2c_device_by_node(np);
	of_node_put(np);
	if (!client)
		return -ENODEV;

	device_lock(&client->dev);	/* no unbind while we look */
	if (client->dev.driver &&
	    !strcmp(client->dev.driver->name, "max77705-typec")) {
		d = dev_get_drvdata(&client->dev);
		if (d && d->dev == &client->dev && d->top == client &&
		    (unsigned int)d->orient <= TYPEC_ORIENTATION_REVERSE &&
		    d->altmode_state <= 7) {
			*orientation = d->orient;
			/*
			 * As power source + data host the MAX77705 firmware enters
			 * DP alt mode itself (measured: AUX answers, link trains)
			 * and the typec driver's state stays 0. ccstat 2 = source.
			 */
			*dp_mode = d->altmode_state == 7 ||
				   (d->role == USB_ROLE_HOST && d->ccstat == 2);
			*irqs = d->irqs;
			ret = 0;
		} else {
			ret = -EPROTO;
		}
	}
	device_unlock(&client->dev);
	put_device(&client->dev);
	return ret;
}

int p3s_dp_sink_state(int *orientation, bool *dp_mode)
{
	unsigned int irqs;

	return typec_read(orientation, dp_mode, &irqs);
}
EXPORT_SYMBOL_GPL(p3s_dp_sink_state);

/* nothing is being sent, so a full restore takes no picture away */
static bool api_idle(void)
{
	return !done(DONE_DECON) && !done(DONE_STREAM) && !done(DONE_BIST);
}

static int api_aux_up(int o)
{
	static const struct {
		const char *name;
		int (*fn)(void);
	} steps[] = {
		{ "recon", cmd_recon }, { "clk", cmd_clk },
		{ "gates", cmd_gates }, { "link", cmd_link },
		{ "iso", cmd_iso }, { "apb", cmd_apb },
		{ "canary", cmd_canary }, { "aux", cmd_aux },
		{ "phy", cmd_phy }, { "gpio", cmd_gpio },
		{ "dpcd", cmd_dpcd },
	};
	int i, ret;

	if (o != 1 && o != 2)
		return -EINVAL;
	if (aux_ready() && dp.phy_orient == o)
		return 0;
	if (!api_idle())
		return -EBUSY;
	/* start from untouched hardware, also after manual debugfs steps */
	ret = cmd_restore();
	if (ret)
		return ret;
	orient = o;
	/* measured with sbu_sel=0: orient 2 needs AUX P/N inversion, orient 1 does not */
	pn_inv = o == 2;
	for (i = 0; i < ARRAY_SIZE(steps); i++) {
		ret = steps[i].fn();
		pr_info("api %s: %d\n", steps[i].name, ret);
		if (ret) {
			cmd_restore();
			return ret;
		}
	}
	return 0;
}

#define PROBE_LOST	2	/* failures in a row: the sink is gone */
#define PROBE_GIVE_UP	6	/* failures until the next Type-C event */

/* The last AUX verdict, protected by dp.lock. */
static struct {
	bool sink;
	int orient;		/* 0: nothing cached */
	unsigned int irqs, fails;
	unsigned long when;
} probe;

/* DPCD_REV over AUX, bringing AUX up first if needed. */
static int probe_dpcd_rev(int o)
{
	u8 rev;
	int ret;

	if (aux_ready() && dp.phy_orient == o) {
		ret = dpcd_rd(0, &rev, 1);
	} else {
		ret = api_aux_up(o);	/* reads DPCD 000-00f itself */
		rev = dp.dpcd[0];
	}
	if (ret)
		return ret;
	return rev >= 0x10 && rev <= 0x14 ? 0 : -EPROTO;
}

bool p3s_dp_sink_probe(int o)
{
	unsigned int irqs = 0;
	bool unused, sink;
	int state_o, ret;

	/* takes the i2c device lock: not under dp.lock */
	typec_read(&state_o, &unused, &irqs);

	mutex_lock(&dp.lock);
	if (o != 1 && o != 2) {
		probe.orient = 0;
		probe.fails = 0;
		if (api_idle())
			probe.sink = false;
		goto out;
	}
	/* no AUX traffic of ours during scanout */
	if (!api_idle())
		goto out;
	if (probe.orient != o || probe.irqs != irqs)
		probe.fails = 0;
	else if (probe.fails >= PROBE_GIVE_UP ||
		 time_before(jiffies, probe.when + 5 * HZ))
		goto out;	/* at most once per 10 s poll */
	probe.orient = o;
	probe.irqs = irqs;
	probe.when = jiffies;

	ret = probe_dpcd_rev(o);
	if (!ret) {
		probe.sink = true;
		probe.fails = 0;
		goto out;
	}
	if (++probe.fails >= PROBE_LOST)
		probe.sink = false;
	pr_info("api sink probe: %d (%u in a row)\n", ret, probe.fails);
	if (probe.fails == PROBE_GIVE_UP) {
		pr_info("api sink probe: giving up until a Type-C event\n");
		cmd_restore();
	}
out:
	sink = probe.sink && (o == 1 || o == 2);
	mutex_unlock(&dp.lock);
	return sink;
}
EXPORT_SYMBOL_GPL(p3s_dp_sink_probe);

int p3s_dp_get_edid(int o, u8 *buf, size_t len)
{
	int ret;

	mutex_lock(&dp.lock);
	ret = api_aux_up(o);
	if (ret)
		goto out;
	ret = cmd_edid();
	if (ret) {
		if (api_idle())
			cmd_restore();
		goto out;
	}
	len = min_t(size_t, len, dp.edid_blob.size);
	memcpy(buf, dp.edid, len);
	ret = len;
out:
	mutex_unlock(&dp.lock);
	return ret;
}
EXPORT_SYMBOL_GPL(p3s_dp_get_edid);

static bool api_link_good(void)
{
	u8 st[3];
	int ret = dpcd_rd(0x202, st, sizeof(st));

	if (ret) {
		pr_info("api: link check: AUX error %d\n", ret);
		return false;
	}
	if (lanes_have(dp.link_lanes, st, 0x7) && (st[2] & 1))
		return true;
	pr_info("api: link check: DPCD 202-204 = %3ph\n", st);
	return false;
}

int p3s_dp_link_up(int o)
{
	int ret;

	mutex_lock(&dp.lock);
	ret = api_aux_up(o);
	if (ret)
		goto out;
	if (done(DONE_TRAIN)) {
		if (api_link_good())
			goto out;
		pr_info("api: link lost, starting over\n");
		if (!api_idle()) {
			ret = -EBUSY;
			goto out;
		}
		ret = cmd_restore();
		if (!ret)
			ret = api_aux_up(o);
		if (ret)
			goto out;
	}
	if (!api_idle()) {
		ret = -EBUSY;
		goto out;
	}
	ret = cmd_edid();
	if (!ret)
		ret = cmd_train();
	if (ret)
		cmd_restore();
out:
	pr_info("api link up: %d\n", ret);
	mutex_unlock(&dp.lock);
	return ret;
}
EXPORT_SYMBOL_GPL(p3s_dp_link_up);

int p3s_dp_scanout_start(const struct p3s_dp_fb *fb)
{
	int ret;

	mutex_lock(&dp.lock);
	if (!api_idle()) {
		ret = -EBUSY;
		goto out;
	}
	/* window 0, DMA channel 2 */
	ret = plane_start(0, 2, fb->fmt, fb->base, fb->width, fb->height,
			  fb->stride_px, 0, P3S_DP_KHZ, "kms buffer");
	/* idle before, so whatever is up now is ours */
	if (ret && cmd_decon_off())
		pr_err("api: DECON2 did not stop after a failed start\n");
out:
	pr_info("api scanout start: %d\n", ret);
	mutex_unlock(&dp.lock);
	return ret;
}
EXPORT_SYMBOL_GPL(p3s_dp_scanout_start);

int p3s_dp_scanout_stop(void)
{
	int ret;

	mutex_lock(&dp.lock);
	ret = cmd_decon_off();
	pr_info("api scanout stop: %d\n", ret);
	mutex_unlock(&dp.lock);
	return ret;
}
EXPORT_SYMBOL_GPL(p3s_dp_scanout_stop);

int p3s_dp_restore(void)
{
	int ret;

	mutex_lock(&dp.lock);
	ret = cmd_restore();
	mutex_unlock(&dp.lock);
	return ret;
}
EXPORT_SYMBOL_GPL(p3s_dp_restore);

static bool audio_possible(void)
{
	return done(DONE_TRAIN) && (done(DONE_STREAM) || done(DONE_BIST));
}

bool p3s_dp_audio_ready(void)
{
	bool ret;

	mutex_lock(&dp.lock);
	ret = audio_possible();
	mutex_unlock(&dp.lock);
	return ret;
}
EXPORT_SYMBOL_GPL(p3s_dp_audio_ready);

int p3s_dp_audio_prepare(bool sine)
{
	int ret = -ENODEV;

	mutex_lock(&dp.lock);
	if (audio_possible()) {
		audio_quiet();
		ret = audio_start(sine);
	}
	mutex_unlock(&dp.lock);
	return ret;
}
EXPORT_SYMBOL_GPL(p3s_dp_audio_prepare);

int p3s_dp_audio_trigger(bool on)
{
	unsigned long flags;
	int ret = 0;

	spin_lock_irqsave(&audio_trig_lock, flags);
	if (dp.audio_on) {
		raw_link(SST1_AUDIO_TIMING_GEN, BIT(0), on);
		raw_link(SST1_AUDIO_CONTROL, A_DMA_REQ_GEN_EN,
			 on ? A_DMA_REQ_GEN_EN : 0);
	} else if (on) {
		ret = -ENODEV;
	}
	spin_unlock_irqrestore(&audio_trig_lock, flags);
	return ret;
}
EXPORT_SYMBOL_GPL(p3s_dp_audio_trigger);

void p3s_dp_audio_off(void)
{
	mutex_lock(&dp.lock);
	audio_quiet();
	mutex_unlock(&dp.lock);
}
EXPORT_SYMBOL_GPL(p3s_dp_audio_off);

void p3s_dp_audio_set_lost(void (*lost)(void))
{
	mutex_lock(&dp.lock);
	dp.audio_lost = lost;
	mutex_unlock(&dp.lock);
}
EXPORT_SYMBOL_GPL(p3s_dp_audio_set_lost);

int p3s_dp_audio_edid(u8 *buf, size_t len)
{
	mutex_lock(&dp.lock);
	len = min_t(size_t, len, dp.edid_blob.size);
	memcpy(buf, dp.edid, len);
	mutex_unlock(&dp.lock);
	return len;
}
EXPORT_SYMBOL_GPL(p3s_dp_audio_edid);

static ssize_t cmd_write(struct file *f, const char __user *ubuf, size_t len,
			 loff_t *pos)
{
	static const struct {
		const char *name;
		int (*fn)(void);
		int (*argfn)(int argc, const u32 *argv);
	} cmds[] = {
		{ "recon", cmd_recon }, { "clk", cmd_clk },
		{ "gates", cmd_gates }, { "link", cmd_link },
		{ "iso", cmd_iso }, { "apb", cmd_apb },
		{ "canary", cmd_canary }, { "phy", cmd_phy },
		{ "aux", cmd_aux }, { "gpio", cmd_gpio },
		{ "dpcd", cmd_dpcd }, { "sweep", cmd_sweep },
		{ "edid", cmd_edid }, { "train", cmd_train },
		{ "bistoff", cmd_bistoff }, { "recon2", cmd_recon2 },
		{ "dpcdrd", NULL, cmd_dpcdrd }, { "bist", NULL, cmd_bist },
	};
	char buf[96] = {}, *p, *name, *tok;
	const char *sub = "";
	u32 argv[8];
	int i, argc = 0, ret = -EINVAL;

	if (len >= sizeof(buf))
		return -EINVAL;
	if (copy_from_user(buf, ubuf, len))
		return -EFAULT;
	p = strim(buf);
	name = strsep(&p, " ");
	/* decon takes a subcommand word before its hex arguments */
	if (!strcmp(name, "decon")) {
		sub = strsep(&p, " ");
		if (!sub)
			return -EINVAL;
	}
	while ((tok = strsep(&p, " "))) {
		if (!*tok)
			continue;
		if (argc >= ARRAY_SIZE(argv) || kstrtou32(tok, 16, &argv[argc]))
			return -EINVAL;
		argc++;
	}

	mutex_lock(&dp.lock);
	if (!strcmp(name, "restore") && !argc) {
		ret = cmd_restore();
	}
	if (!strcmp(name, "decon")) {
		pr_info("cmd decon: start (%s)\n", sub);
		ret = cmd_decon(sub, argc, argv);
		pr_info("cmd decon: %d\n", ret);
	}
	for (i = 0; i < ARRAY_SIZE(cmds); i++) {
		if (strcmp(name, cmds[i].name) || (!cmds[i].argfn && argc))
			continue;
		pr_info("cmd %s: start\n", cmds[i].name);
		ret = cmds[i].argfn ? cmds[i].argfn(argc, argv) : cmds[i].fn();
		pr_info("cmd %s: %d\n", cmds[i].name, ret);
	}
	mutex_unlock(&dp.lock);
	return ret ? ret : len;
}

static const struct file_operations cmd_fops = {
	.owner = THIS_MODULE,
	.write = cmd_write,
};

static int status_show(struct seq_file *s, void *unused)
{
	mutex_lock(&dp.lock);
	seq_printf(s, "done %03lx\nundo %d\norient %d\npins %s\nsbu_sel %d\npn_inv %d\n",
		   dp.done, dp.nundo, orient, pins, sbu_sel, pn_inv);
	if (dp.dpcd_ok)
		seq_printf(s, "dpcd %16ph\n", dp.dpcd);
	seq_printf(s, "edid_bytes %lu\n", dp.edid_blob.size);
	seq_printf(s, "link_rate %02x\nlanes %u\ntrained %d\nlane_status %3ph\nbist_mode %x\n",
		   dp.link_rate, dp.link_lanes, done(DONE_TRAIN), dp.lane_st,
		   dp.bist_mode);
	seq_printf(s, "decon %d\nstream %d\ndecon_ch %d\n", done(DONE_DECON),
		   done(DONE_STREAM), dp.dch);
	mutex_unlock(&dp.lock);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(status);

static struct gpiod_lookup_table p3s_dp_gpios = {
	.dev_id = "p3s_dp",
	.table = {
		GPIO_LOOKUP("gpp13", 3, "aux-oe", GPIO_ACTIVE_HIGH),
		GPIO_LOOKUP("gpp12", 0, "sbu-sel", GPIO_ACTIVE_HIGH),
		GPIO_LOOKUP("gpm17", 0, "usb-dir", GPIO_ACTIVE_HIGH),
		{ }
	},
};

static void p3s_dp_release(void)
{
	int i;

	if (!IS_ERR_OR_NULL(dp.usb_dir))
		gpiod_put(dp.usb_dir);
	if (!IS_ERR_OR_NULL(dp.sbu))
		gpiod_put(dp.sbu);
	if (!IS_ERR_OR_NULL(dp.aux_oe))
		gpiod_put(dp.aux_oe);
	if (!IS_ERR_OR_NULL(dp.pdev))
		platform_device_unregister(dp.pdev);
	gpiod_remove_lookup_table(&p3s_dp_gpios);
	if (dp.link)
		iounmap(dp.link);
	if (dp.pma)
		iounmap(dp.pma);
	if (dp.combo)
		iounmap(dp.combo);
	if (dp.cmu)
		iounmap(dp.cmu);
	for (i = 0; i < ARRAY_SIZE(dpu_maps); i++)
		if (dpu_maps[i].va)
			iounmap(dpu_maps[i].va);
	of_node_put(dp.phy_np);
}

static int __init p3s_dp_init(void)
{
	int i, ret = -ENODEV;

	if (!of_machine_is_compatible("samsung,p3s") &&
	    !of_machine_is_compatible("samsung,exynos2100"))
		return -ENODEV;

	mutex_init(&dp.lock);
	gpiod_add_lookup_table(&p3s_dp_gpios);

	dp.phy_np = of_find_compatible_node(NULL, NULL,
					    "samsung,exynos2100-usb31drd-phy");
	if (!dp.phy_np)
		goto err;
	dp.pmu = syscon_regmap_lookup_by_phandle(dp.phy_np, "samsung,pmu-syscon");
	if (IS_ERR(dp.pmu)) {
		ret = PTR_ERR(dp.pmu);
		goto err;
	}

	ret = -ENOMEM;
	dp.link = ioremap(DP_LINK_BASE, DP_LINK_SIZE);
	dp.pma = ioremap(PHY_PMA_BASE, PHY_PMA_SIZE);
	dp.combo = ioremap(COMBO_BASE, COMBO_SIZE);
	dp.cmu = ioremap(CMU_HSI0_BASE, CMU_HSI0_SIZE);
	if (!dp.link || !dp.pma || !dp.combo || !dp.cmu)
		goto err;

	for (i = 0; i < ARRAY_SIZE(dpu_maps); i++) {
		dpu_maps[i].va = ioremap(dpu_maps[i].base, dpu_maps[i].size);
		if (!dpu_maps[i].va)
			goto err;
	}
	dp.dch = -1;

	dp.pdev = platform_device_register_simple("p3s_dp", PLATFORM_DEVID_NONE,
						  NULL, 0);
	if (IS_ERR(dp.pdev)) {
		ret = PTR_ERR(dp.pdev);
		goto err;
	}
	dp.aux_oe = gpiod_get(&dp.pdev->dev, "aux-oe", GPIOD_ASIS);
	dp.sbu = gpiod_get(&dp.pdev->dev, "sbu-sel", GPIOD_ASIS);
	dp.usb_dir = gpiod_get(&dp.pdev->dev, "usb-dir", GPIOD_ASIS);
	if (IS_ERR(dp.aux_oe) || IS_ERR(dp.sbu) || IS_ERR(dp.usb_dir)) {
		pr_err("gpio: aux_oe %d sbu %d usb_dir %d\n",
		       PTR_ERR_OR_ZERO(dp.aux_oe), PTR_ERR_OR_ZERO(dp.sbu),
		       PTR_ERR_OR_ZERO(dp.usb_dir));
		ret = -ENODEV;
		goto err;
	}

	dp.edid_blob.data = dp.edid;
	dp.dir = debugfs_create_dir("p3s_dp", NULL);
	debugfs_create_file("cmd", 0200, dp.dir, NULL, &cmd_fops);
	debugfs_create_file("status", 0444, dp.dir, NULL, &status_fops);
	debugfs_create_blob("edid", 0444, dp.dir, &dp.edid_blob);
	pr_info("loaded, no register touched yet (orient=%d pins=%s)\n",
		orient, pins);
	return 0;
err:
	p3s_dp_release();
	return ret;
}

static void __exit p3s_dp_exit(void)
{
	debugfs_remove_recursive(dp.dir);
	mutex_lock(&dp.lock);
	cmd_restore();
	mutex_unlock(&dp.lock);
	p3s_dp_release();
	pr_info("unloaded\n");
}

module_init(p3s_dp_init);
module_exit(p3s_dp_exit);

MODULE_DESCRIPTION("p3s Exynos 2100 DisplayPort link bring-up probe");
MODULE_LICENSE("GPL");
