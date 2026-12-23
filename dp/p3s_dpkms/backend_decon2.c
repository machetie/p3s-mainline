// SPDX-License-Identifier: GPL-2.0
/*
 * DECON2 + DPP2 + DP SST1 backend. The hardware code is in p3s_dp.ko
 * (../p3s_dp/p3s_dp.h); this file owns the scanout buffer.
 *
 * The buffer is always mapped write-combined: the CPU only writes it and the
 * DPU reads it by physical address without snooping, so a flush is just a
 * write barrier and every allocation path behaves the same.
 *
 * The DECON2 frame start interrupt, which p3s_dp.ko does not use, is handled
 * here and drives the KMS vblank while the scanout runs. It is unmasked only
 * while DRM wants vblank. Only DECON2 INT_EN and INT_PEND are touched.
 */

#include <linux/delay.h>
#include <linux/device.h>
#include <linux/dma-map-ops.h>
#include <linux/dma-mapping.h>
#include <linux/gfp.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/irqdomain.h>
#include <linux/jiffies.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/timer.h>
#include <linux/vmalloc.h>

#include <drm/drm_edid.h>
#include <drm/drm_rect.h>

#include "p3s_dpkms.h"
#include "../p3s_dp/p3s_dp.h"

static int orient;
module_param(orient, int, 0644);
MODULE_PARM_DESC(orient, "decon2: Type-C orientation 1 or 2; 0 (default) reads it from the max77705 driver");

static ulong scanout_phys;
module_param(scanout_phys, ulong, 0444);
MODULE_PARM_DESC(scanout_phys, "decon2: physical address of a reserved (not System RAM) scanout region");

static ulong scanout_size;
module_param(scanout_size, ulong, 0444);
MODULE_PARM_DESC(scanout_size, "decon2: size of that region in bytes");

/* the live panel buffer, never to be used as ours */
#define SPLASH_START	0xfa000000UL
#define SPLASH_END	(SPLASH_START + 1440 * 3200 * 4)

/* vendor regs-decon.h (cal_2100) */
#define DECON2_BASE		0x19f02000UL
#define DECON2_SIZE		0x1000
#define DECON_INT_EN		0x060
#define  INT_EN_ALL		BIT(0)
#define  INT_EN_FRAME_START	BIT(12)
#define DECON_INT_PEND		0x070	/* write 1 to clear */
#define  INT_PEND_FRAME_START	BIT(12)
/* vendor INTREQ__DPUB_DECON2_FRAME_START */
#define DECON2_SPI_FRAME_START	256

#define VBLANK_CHECK_MS		100
#define VBLANK_STORM		50	/* interrupts within one jiffy */

enum buf_type { BUF_DMA, BUF_RESERVED };

struct decon2 {
	enum buf_type type;
	void *vaddr;
	dma_addr_t phys;
	size_t size;
	unsigned int width, height;
	bool scanning;		/* DECON2 may be reading the buffer */
	bool touched;		/* link hardware was used since restore */
	int last_state;		/* last logged detect result */

	void __iomem *regs;	/* DECON2, NULL without vblank */
	int irq;
	/*
	 * Protects INT_EN, irq_on, wanted, probing, stormed and irqs_seen.
	 * Taken inside DRM's vblank locks: never call into DRM with it held.
	 */
	spinlock_t lock;
	bool irq_on;		/* between vblank_start() and vblank_stop() */
	bool wanted;		/* DRM has vblank enabled */
	bool probing;		/* vblank_start() is checking the interrupt */
	bool stormed;		/* interrupt line disabled for good */
	unsigned int irqs;	/* frame starts seen */
	unsigned int irqs_seen;	/* irqs at the last watchdog run */
	unsigned long storm_jiffy;
	unsigned int storm_count;
	struct timer_list watchdog;
	struct p3s_backend *be;
};

/*
 * dma_alloc_wc(): from the CMA area with DMA_CMA (any size that fits there),
 * else one page allocator block, at most MAX_PAGE_ORDER. The display DMA gets
 * a physical address: this device has no IOMMU and no dma-ranges, so the DMA
 * address is that address, which is checked against the CPU mapping.
 * (alloc_contig_pages() cannot take pages from the CMA area.)
 */
static int decon2_alloc_dma(struct p3s_backend *be, struct decon2 *d,
			    size_t size)
{
	phys_addr_t phys;
	void *vaddr;

	if (!IS_ENABLED(CONFIG_DMA_CMA) && get_order(size) > MAX_PAGE_ORDER)
		return -E2BIG;
	vaddr = dma_alloc_wc(be->dev, size, &d->phys,
			     GFP_KERNEL | __GFP_NOWARN);
	if (!vaddr)
		return -ENOMEM;
	phys = is_vmalloc_addr(vaddr) ?
	       page_to_phys(vmalloc_to_page(vaddr)) : virt_to_phys(vaddr);
	if (phys != d->phys) {
		dev_err(be->dev, "decon2: DMA address %pad is not physical %pa\n",
			&d->phys, &phys);
		dma_free_wc(be->dev, size, vaddr, d->phys);
		return -EIO;
	}
	d->vaddr = vaddr;
	d->size = size;
	d->type = BUF_DMA;
	return 0;
}

static int decon2_map_reserved(struct p3s_backend *be, struct decon2 *d,
			       size_t size)
{
	void *vaddr;

	if (!scanout_phys && !scanout_size)
		return -ENOENT;
	if (scanout_size < size || scanout_phys & 0xf ||
	    scanout_phys < 0x80000000UL || scanout_phys > U32_MAX - size ||
	    (scanout_phys < SPLASH_END && scanout_phys + size > SPLASH_START)) {
		dev_err(be->dev, "decon2: bad scanout_phys/scanout_size (need %zu bytes)\n",
			size);
		return -EINVAL;
	}
	/* refuses System RAM, so a region that is not reserved fails here */
	vaddr = devm_memremap(be->dev, scanout_phys, size, MEMREMAP_WC);
	if (IS_ERR(vaddr))
		return PTR_ERR(vaddr);
	d->vaddr = vaddr;
	d->phys = scanout_phys;
	d->size = size;
	d->type = BUF_RESERVED;
	return 0;
}

/* Vblank */

/* Under d->lock, and only while DECON2 may be accessed. */
static void decon2_int_apply(struct decon2 *d)
{
	bool on = d->irq_on && !d->stormed && (d->wanted || d->probing);

	writel(on ? INT_EN_ALL | INT_EN_FRAME_START : 0,
	       d->regs + DECON_INT_EN);
}

/* Under d->lock. */
static void decon2_watchdog_arm(struct decon2 *d)
{
	d->irqs_seen = READ_ONCE(d->irqs);
	mod_timer(&d->watchdog, jiffies + msecs_to_jiffies(VBLANK_CHECK_MS / 2));
}

static irqreturn_t decon2_irq(int irq, void *data)
{
	struct p3s_backend *be = data;
	struct decon2 *d = be->priv;
	unsigned long now = jiffies;
	unsigned long flags;

	/*
	 * Counted before the pending check: a level interrupt that does not
	 * drop, whatever raises it, would hang the CPU.
	 */
	if (now != d->storm_jiffy) {
		d->storm_jiffy = now;
		d->storm_count = 0;
	}
	if (++d->storm_count > VBLANK_STORM) {
		spin_lock_irqsave(&d->lock, flags);
		d->stormed = true;
		decon2_int_apply(d);
		spin_unlock_irqrestore(&d->lock, flags);
		disable_irq_nosync(irq);
		dev_err(be->dev, "decon2: interrupt storm, vblank interrupt off\n");
		return IRQ_HANDLED;
	}

	if (!(readl(d->regs + DECON_INT_PEND) & INT_PEND_FRAME_START))
		return IRQ_NONE;
	writel(INT_PEND_FRAME_START, d->regs + DECON_INT_PEND);

	WRITE_ONCE(d->irqs, d->irqs + 1);
	p3s_dpkms_vblank(be);

	return IRQ_HANDLED;
}

/*
 * The interrupt can stop under us (p3s_dp debugfs, a storm): a commit must not
 * then wait for a vblank that never comes. Report one from here instead. Runs
 * only while DRM has vblank enabled.
 */
static void decon2_watchdog(struct timer_list *t)
{
	struct decon2 *d = timer_container_of(d, t, watchdog);
	bool missed = false;
	unsigned long flags;

	spin_lock_irqsave(&d->lock, flags);
	if (d->irq_on && d->wanted) {
		missed = READ_ONCE(d->irqs) == d->irqs_seen;
		decon2_watchdog_arm(d);
	}
	spin_unlock_irqrestore(&d->lock, flags);

	/* outside the lock: DRM calls vblank_ctrl() under its vblank locks */
	if (missed)
		p3s_dpkms_vblank(d->be);
}

/*
 * DRM enables or disables vblank. Atomic context. The wish is kept while the
 * scanout is stopped, and applied by the next start.
 */
static void p3s_decon2_vblank_ctrl(struct p3s_backend *be, bool on)
{
	struct decon2 *d = be->priv;
	unsigned long flags;

	spin_lock_irqsave(&d->lock, flags);
	d->wanted = on;
	if (d->irq_on) {
		/* drop a frame start left from while it was masked */
		if (on)
			writel(INT_PEND_FRAME_START, d->regs + DECON_INT_PEND);
		decon2_int_apply(d);
		if (on)
			decon2_watchdog_arm(d);
		else
			timer_delete(&d->watchdog);
	}
	spin_unlock_irqrestore(&d->lock, flags);
}

/* Without the interrupt the driver works as before, with no vblank. */
static void decon2_vblank_init(struct p3s_backend *be, struct decon2 *d)
{
	struct of_phandle_args args = {
		.args_count = 3,
		.args = { 0 /* GIC_SPI */, DECON2_SPI_FRAME_START,
			  IRQ_TYPE_LEVEL_HIGH },
	};
	void __iomem *regs;
	unsigned int virq;
	int ret;

	regs = devm_ioremap(be->dev, DECON2_BASE, DECON2_SIZE);
	args.np = of_find_compatible_node(NULL, NULL, "arm,gic-v3");
	virq = regs && args.np ? irq_create_of_mapping(&args) : 0;
	of_node_put(args.np);
	if (!virq) {
		dev_warn(be->dev, "decon2: cannot map the frame interrupt, no vblank\n");
		return;
	}
	d->irq = virq;
	ret = devm_request_irq(be->dev, virq, decon2_irq, IRQF_NO_AUTOEN,
			       "p3s-decon2-vblank", be);
	if (ret) {
		dev_warn(be->dev, "decon2: request_irq %u: %d, no vblank\n",
			 virq, ret);
		return;
	}
	d->regs = regs;
}

/* Only while DECON2 is not being accessed otherwise: it runs or has run. */
static void decon2_vblank_stop(struct decon2 *d)
{
	unsigned long flags;

	if (!d->irq_on)
		return;
	/* from here on neither the watchdog nor vblank_ctrl() acts */
	spin_lock_irqsave(&d->lock, flags);
	d->irq_on = false;
	d->probing = false;
	decon2_int_apply(d);
	spin_unlock_irqrestore(&d->lock, flags);
	timer_delete_sync(&d->watchdog);
	disable_irq(d->irq);
	writel(INT_PEND_FRAME_START, d->regs + DECON_INT_PEND);
}

/* DECON2 runs: its reset at the start has cleared INT_EN. */
static void decon2_vblank_start(struct p3s_backend *be, struct decon2 *d)
{
	unsigned long flags;
	unsigned int before;
	int i;

	if (!d->regs || d->stormed)
		return;
	before = READ_ONCE(d->irqs);
	spin_lock_irqsave(&d->lock, flags);
	writel(INT_PEND_FRAME_START, d->regs + DECON_INT_PEND);
	d->irq_on = true;
	d->probing = true;
	spin_unlock_irqrestore(&d->lock, flags);
	enable_irq(d->irq);
	/* unmasked for the check below even if DRM does not want it */
	spin_lock_irqsave(&d->lock, flags);
	decon2_int_apply(d);
	spin_unlock_irqrestore(&d->lock, flags);

	/* the interrupt number is untested: see it fire before relying on it */
	for (i = 0; i < VBLANK_CHECK_MS / 10; i++) {
		if (READ_ONCE(d->irqs) - before >= 2)
			break;
		msleep(10);
	}
	if (READ_ONCE(d->irqs) - before < 2 || d->stormed) {
		dev_warn(be->dev, "decon2: no frame interrupt (INT_EN %08x INT_PEND %08x), no vblank\n",
			 readl(d->regs + DECON_INT_EN),
			 readl(d->regs + DECON_INT_PEND));
		decon2_vblank_stop(d);
		return;
	}
	spin_lock_irqsave(&d->lock, flags);
	d->probing = false;
	decon2_int_apply(d);
	if (d->wanted)
		decon2_watchdog_arm(d);
	spin_unlock_irqrestore(&d->lock, flags);
	dev_info(be->dev, "decon2: vblank from irq %d\n", d->irq);
}

static bool p3s_decon2_has_vblank(struct p3s_backend *be)
{
	struct decon2 *d = be->priv;

	return d->irq_on;
}

static int p3s_decon2_init(struct p3s_backend *be)
{
	static const char * const how[] = {
		[BUF_DMA] = "dma_alloc_wc",
		[BUF_RESERVED] = "reserved region",
	};
	const size_t full = 1920 * 1080 * 4, small = 1280 * 720 * 4;
	struct decon2 *d;
	int ret;

	d = devm_kzalloc(be->dev, sizeof(*d), GFP_KERNEL);
	if (!d)
		return -ENOMEM;
	d->last_state = -1;
	ret = dma_set_mask_and_coherent(be->dev, DMA_BIT_MASK(32));
	if (ret)
		return ret;
	if (dev_is_dma_coherent(be->dev)) {
		dev_err(be->dev, "decon2: device is marked coherent\n");
		return -EIO;
	}

	d->width = 1920;
	d->height = 1080;
	ret = decon2_alloc_dma(be, d, full);
	if (ret) {
		ret = decon2_map_reserved(be, d, full);
		/* a region was asked for and is unusable: say so */
		if (ret && ret != -ENOENT)
			return ret;
	}
	if (ret) {
		d->width = 1280;
		d->height = 720;
		ret = decon2_alloc_dma(be, d, small);
	}
	if (ret) {
		dev_err(be->dev, "decon2: no scanout buffer: %d\n", ret);
		return ret;
	}
	memset(d->vaddr, 0, d->size);
	wmb();
	dev_info(be->dev, "decon2: %ux%u buffer at %pad (%s)\n", d->width,
		 d->height, &d->phys, how[d->type]);
	be->priv = d;
	d->be = be;
	spin_lock_init(&d->lock);
	timer_setup(&d->watchdog, decon2_watchdog, 0);
	if (be->vblank)
		decon2_vblank_init(be, d);
	else
		dev_info(be->dev, "decon2: vblank=0, no frame interrupt\n");

	return 0;
}

static void p3s_decon2_fini(struct p3s_backend *be)
{
	struct decon2 *d = be->priv;

	decon2_vblank_stop(d);
	/* also covers a disable() that timed out */
	if ((d->touched || d->scanning) && p3s_dp_restore()) {
		dev_err(be->dev, "decon2: DECON2 still running, buffer at %pad is leaked; reboot\n",
			&d->phys);
		if (d->type == BUF_RESERVED)
			dev_err(be->dev, "decon2: its mapping goes away, the region stays in use\n");
		return;
	}
	if (d->type == BUF_DMA)
		dma_free_wc(be->dev, d->size, d->vaddr, d->phys);
}

static int p3s_decon2_scanout_map(struct p3s_backend *be,
				  struct p3s_scanout *so)
{
	struct decon2 *d = be->priv;

	so->vaddr = d->vaddr;
	so->width = d->width;
	so->height = d->height;
	so->pitch = d->width * 4;
	so->size = d->size;

	return 0;
}

/* The orientation to use if Type-C allows a DP sink, else a negative error. */
static int decon2_sink(struct p3s_backend *be)
{
	bool dp_mode = false;
	int o = 0, ret;

	ret = p3s_dp_sink_state(&o, &dp_mode);
	if (ret) {
		dev_warn_once(be->dev, "decon2: cannot read the max77705 state (%d)%s\n",
			      ret, orient ? ", trusting the orient parameter" : "; set orient=1 or 2");
		return orient == 1 || orient == 2 ? orient : ret;
	}
	if (!dp_mode)
		return -ENOTCONN;
	if (orient == 1 || orient == 2)
		return orient;

	return o == 1 || o == 2 ? o : -ENOTCONN;
}

static enum drm_connector_status p3s_decon2_detect(struct p3s_backend *be)
{
	struct decon2 *d = be->priv;
	int o = decon2_sink(be), state;
	bool sink;

	if (o > 0)
		d->touched = true;	/* the probe uses the hardware */
	sink = p3s_dp_sink_probe(o);
	state = o > 0 && !sink ? -ENOTCONN : o;
	if (state != d->last_state) {
		dev_info(be->dev, "decon2: sink %s %d\n",
			 state > 0 ? "connected, orient" : "not connected,",
			 state);
		d->last_state = state;
	}
	if (sink)
		return connector_status_connected;
	/*
	 * Unplugged and idle: forget the link so a replug starts clean. While
	 * Type-C still shows a candidate, AUX stays up for the next probe.
	 */
	if (o < 0 && d->touched && !d->scanning && !p3s_dp_restore())
		d->touched = false;

	return connector_status_disconnected;
}

static const struct drm_edid *p3s_decon2_get_edid(struct p3s_backend *be,
						  struct drm_connector *connector)
{
	const struct drm_edid *edid = NULL;
	struct decon2 *d = be->priv;
	int o = decon2_sink(be), len;
	u8 *buf;

	if (o < 0)
		return NULL;
	buf = kmalloc(512, GFP_KERNEL);
	if (!buf)
		return NULL;
	d->touched = true;
	len = p3s_dp_get_edid(o, buf, 512);
	if (len > 0)
		edid = drm_edid_alloc(buf, len);
	else
		dev_err(be->dev, "decon2: EDID read failed: %d\n", len);
	kfree(buf);

	return edid;
}

/*
 * The wire timing is always 1080p60 at 148.5 MHz (the clock source of DECON2
 * is not under our control). With the small buffer, 720p60 is offered and its
 * pixels are centred 1:1 inside that timing.
 */
static enum drm_mode_status
p3s_decon2_mode_valid(struct p3s_backend *be,
		      const struct drm_display_mode *mode)
{
	struct decon2 *d = be->priv;

	if (d->width == 1280)
		return mode->clock == 74250 && drm_mode_vrefresh(mode) == 60 &&
		       !(mode->flags & DRM_MODE_FLAG_INTERLACE) ?
		       MODE_OK : MODE_BAD;

	if (mode->clock != P3S_DP_KHZ || mode->flags & DRM_MODE_FLAG_INTERLACE ||
	    mode->hsync_start != 1920 + 88 || mode->hsync_end != 1920 + 132 ||
	    mode->htotal != 2200 || mode->vsync_start != 1080 + 4 ||
	    mode->vsync_end != 1080 + 9 || mode->vtotal != 1125)
		return MODE_BAD;

	return MODE_OK;
}

static int p3s_decon2_enable(struct p3s_backend *be,
			     const struct drm_display_mode *mode)
{
	struct decon2 *d = be->priv;
	struct p3s_dp_fb fb = {
		.base = lower_32_bits(d->phys),
		.width = d->width,
		.height = d->height,
		.stride_px = d->width,
		.fmt = P3S_DP_FMT_XRGB8888,
	};
	int o = decon2_sink(be), ret;

	if (o < 0) {
		dev_err(be->dev, "decon2: no DisplayPort sink (%d)\n", o);
		return o;
	}
	d->touched = true;
	ret = p3s_dp_link_up(o);
	if (ret)
		return ret;
	wmb();
	ret = p3s_dp_scanout_start(&fb);
	/*
	 * On failure p3s_dp has tried to stop DECON2; if that timed out, the
	 * restore in fini() fails too and the buffer is kept.
	 */
	d->scanning = !ret;
	if (!ret)
		decon2_vblank_start(be, d);

	return ret;
}

static void p3s_decon2_disable(struct p3s_backend *be)
{
	struct decon2 *d = be->priv;

	decon2_vblank_stop(d);
	if (p3s_dp_scanout_stop()) {
		dev_err(be->dev, "decon2: DECON2 did not stop, left as it is\n");
		return;
	}
	d->scanning = false;
}

/* DECON2 rescans the buffer by itself: only drain the write-combine buffer. */
static void p3s_decon2_flush(struct p3s_backend *be,
			     const struct drm_rect *rect)
{
	wmb();
}

const struct p3s_backend_ops p3s_decon2_ops = {
	.name		= "decon2",
	.init		= p3s_decon2_init,
	.fini		= p3s_decon2_fini,
	.scanout_map	= p3s_decon2_scanout_map,
	.detect		= p3s_decon2_detect,
	.get_edid	= p3s_decon2_get_edid,
	.mode_valid	= p3s_decon2_mode_valid,
	.enable		= p3s_decon2_enable,
	.disable	= p3s_decon2_disable,
	.flush		= p3s_decon2_flush,
	.has_vblank	= p3s_decon2_has_vblank,
	.vblank_ctrl	= p3s_decon2_vblank_ctrl,
};
