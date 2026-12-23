// SPDX-License-Identifier: GPL-2.0
/*
 * The panel pipe: zero-copy flips of DMA channel 1 under DECON0, which runs as
 * the bootloader set it up (command mode, DSC, window 2, trigger). Registers
 * written: DMA channel 1 +0x08 (format), +0x10, +0x14, +0x18, +0x40, DECON0
 * SHD_REQ (window 2 bit only) and INT_PEND (frame start only). TRIG_CON: only
 * to switch the hardware trigger on again when it is found off, see
 * panel_trigger_heal(). INT_EN is never written.
 *
 * DPMS: with the CRTC off, the pipe is parked on the black splash while the
 * panel is still awake (the latch needs TE), then the panel is put to sleep
 * through its backlight device (exynos_dsim_bl), which wakes it again.
 *
 * A flip is a new base address and a shadow update request; the hardware takes
 * it at the next frame start. The flip event is sent from the frame start
 * interrupt once the latched copy reads the new address. There is no IOMMU: a
 * buffer is kept referenced for as long as the DMA may read it.
 */

#include <linux/aperture.h>
#include <linux/backlight.h>
#include <linux/bitfield.h>
#include <linux/clk.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/iopoll.h>
#include <linux/jiffies.h>
#include <linux/list.h>
#include <linux/mm.h>
#include <linux/platform_device.h>
#include <linux/pm_domain.h>
#include <linux/string.h>
#include <linux/vmalloc.h>

#include <drm/drm_atomic.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_drv.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_framebuffer.h>
#include <drm/drm_gem.h>
#include <drm/drm_gem_dma_helper.h>
#include <drm/drm_gem_framebuffer_helper.h>
#include <drm/drm_modes.h>
#include <drm/drm_modeset_helper_vtables.h>
#include <drm/drm_print.h>
#include <drm/drm_probe_helper.h>
#include <drm/drm_vblank.h>

#include "panel.h"

/* DECON0 main */
#define DECON_GLOBAL_CON	0x20
/* bit 5 was seen both set and clear: taken to be the idle status */
#define  GLOBAL_STATUS_IDLE	BIT(5)
#define  GLOBAL_WANT		0x113
#define DECON_TRIG_CON		0x30
#define  TRIG_HW_EN		BIT(0)
#define  TRIG_MASK		BIT(4)
#define DECON_HW_TE_CNT		0x38
#define DECON_SHD_REQ		0x50
#define  SHD_REQ_WIN2		BIT(2)
#define DECON_INT_EN		0x60
#define  INT_EN_ALL		BIT(0)
#define  INT_FRAME_START	BIT(12)
#define DECON_INT_PEND		0x70	/* write 1 to clear */
/* window 2, in the win and wincon blocks */
#define WIN2_END		0x2010
#define WINCON2			0x2000
/* DMA channel 1 */
#define DMA_IN_CTRL_0		0x08
#define  IN_CTRL_FORMAT		GENMASK(13, 8)
#define  FORMAT_ARGB8888	0
#define  FORMAT_XRGB8888	4
#define DMA_SRC_SIZE		0x10
#define DMA_SRC_OFFSET		0x14
#define DMA_IMG_SIZE		0x18
#define DMA_BASE		0x40
#define DMA_LATCHED		0x400

#define SPLASH_BASE		0xfa000000u
#define PANEL_PITCH		(P3S_PANEL_WIDTH * 4)
#define PANEL_BYTES		(PANEL_PITCH * P3S_PANEL_HEIGHT)
#define PANEL_SIZE_REG		(P3S_PANEL_HEIGHT << 16 | P3S_PANEL_WIDTH)
#define PANEL_END_REG		((P3S_PANEL_HEIGHT - 1) << 16 | \
				 (P3S_PANEL_WIDTH - 1))

#define NUM_CLKS		6
#define LATCH_US		100000
#define FLIP_TIMEOUT_MS		100
#define WATCHDOG_MS		50
#define STORM_PER_JIFFY		50
#define TE_WAIT_US		200000
#define PANEL_BACKLIGHT		"s6e3had-backlight"
/* the mark left on the screen by rmmod: dim blue, top rows */
#define UNLOAD_PIXEL		0xff000060
#define UNLOAD_ROWS		64

/* The only place a register is written. */
static void panel_write(void __iomem *reg, u32 val)
{
	writel(val, reg);
}

/*
 * DECON0 starts a frame, and so latches a new base, only on a TE from the
 * panel while its hardware trigger is on. The trigger is found off again
 * (TRIG_CON 0x3070, as the bootloader leaves it) during boot and after other
 * parts of the display block stop. What switches it off is not known: no
 * kernel code does (dp/results/panel-s7-ladder-2026-12-23.md). The backlight
 * driver masks the trigger around its DCS sequences with bit 4 alone and never
 * clears bit 0, so a clear bit 0 is not its doing and is set again here.
 */
static bool panel_trigger_heal(struct p3s_panel *p)
{
	u32 trig = readl(p->main + DECON_TRIG_CON);

	if (trig & TRIG_HW_EN)
		return false;
	panel_write(p->main + DECON_TRIG_CON, (trig & ~TRIG_MASK) | TRIG_HW_EN);
	dev_warn_ratelimited(p->dev, "panel: hardware trigger was off (TRIG_CON 0x%08x), switched on again\n",
			     trig);
	return true;
}

/* Step 1: clocks and power domains */

static void panel_domains_release(void *data)
{
	struct p3s_panel *p = data;
	int i;

	/* DECON0 runs on: powering it off now could hang the bus */
	if (p->taken)
		return;
	for (i = P3S_PANEL_DOMAINS - 1; i >= 0; i--) {
		if (p->pd_link[i])
			device_link_del(p->pd_link[i]);
		if (!IS_ERR_OR_NULL(p->pd_dev[i]))
			dev_pm_domain_detach(p->pd_dev[i], true);
	}
}

/*
 * After a takeover the domains are never detached, and a second attach fails
 * on the duplicate device name. A reload of the module takes the ones that are
 * still on the display device's supplier links. Nothing else changes those
 * links while this device is being probed.
 */
static bool panel_domains_reuse(struct p3s_panel *p)
{
	struct device_link *link;
	unsigned int i, found = 0;

	list_for_each_entry(link, &p->dev->links.suppliers, c_node) {
		if (sscanf(dev_name(link->supplier), "genpd:%u:", &i) != 1 ||
		    i >= P3S_PANEL_DOMAINS || p->pd_dev[i])
			continue;
		p->pd_dev[i] = link->supplier;
		p->pd_link[i] = link;
		found++;
	}

	return found == P3S_PANEL_DOMAINS;
}

/* As simpledrm_device_attach_genpd(), but any failure fails the probe. */
static int panel_domains_hold(struct p3s_panel *p)
{
	struct device *dev = p->dev;
	int i, ret;

	if (panel_domains_reuse(p)) {
		dev_info(dev, "panel: reload, power domains still held\n");
		p->taken = true;
		return 0;
	}

	ret = devm_add_action_or_reset(dev, panel_domains_release, p);
	if (ret)
		return ret;
	for (i = 0; i < P3S_PANEL_DOMAINS; i++) {
		p->pd_dev[i] = dev_pm_domain_attach_by_id(dev, i);
		if (IS_ERR_OR_NULL(p->pd_dev[i])) {
			ret = p->pd_dev[i] ? PTR_ERR(p->pd_dev[i]) : -ENODEV;
			return dev_err_probe(dev, ret, "power domain %d\n", i);
		}
		p->pd_link[i] = device_link_add(dev, p->pd_dev[i],
						DL_FLAG_STATELESS |
						DL_FLAG_PM_RUNTIME |
						DL_FLAG_RPM_ACTIVE);
		if (!p->pd_link[i])
			return dev_err_probe(dev, -ENODEV,
					     "power domain %d link\n", i);
	}

	return 0;
}

/* Step 2: registers and gate */

static void __iomem *panel_map(struct platform_device *pdev, const char *name,
			       resource_size_t min)
{
	struct resource *res;

	/* not claimed: p3s_dp and the backlight driver map DECON0 too */
	res = platform_get_resource_byname(pdev, IORESOURCE_MEM, name);
	if (!res || resource_size(res) < min)
		return NULL;

	return devm_ioremap(&pdev->dev, res->start, resource_size(res));
}

/*
 * Reads only: the pipe is as the bootloader left it, showing the splash with no
 * flip pending, and the panel is awake.
 */
static int panel_gate(struct p3s_panel *p)
{
	const struct {
		const char *name;
		void __iomem *reg;
		u32 mask, want;
	} gate[] = {
		{ "global_con", p->main + DECON_GLOBAL_CON,
		  ~(u32)GLOBAL_STATUS_IDLE, GLOBAL_WANT },
		{ "wincon2", p->wincon + WINCON2, 0xf1, 0x11 },
		{ "win2_end", p->win + WIN2_END, ~0u, PANEL_END_REG },
		{ "dma1_src_size", p->dma + DMA_SRC_SIZE, ~0u, PANEL_SIZE_REG },
		{ "dma1_src_offset", p->dma + DMA_SRC_OFFSET, ~0u, 0 },
		{ "dma1_img_size", p->dma + DMA_IMG_SIZE, ~0u, PANEL_SIZE_REG },
		{ "dma1_base", p->dma + DMA_BASE, ~0u, SPLASH_BASE },
		{ "dma1_latched_base", p->dma + DMA_LATCHED + DMA_BASE, ~0u,
		  SPLASH_BASE },
		{ "shd_req", p->main + DECON_SHD_REQ, SHD_REQ_WIN2, 0 },
		{ "int_en", p->main + DECON_INT_EN,
		  INT_EN_ALL | INT_FRAME_START, INT_EN_ALL | INT_FRAME_START },
	};
	u32 v, format;
	u16 te;
	int i;

	for (i = 0; i < ARRAY_SIZE(gate); i++) {
		/* logged first, so that a hang names it */
		dev_info(p->dev, "panel gate: reading %s\n", gate[i].name);
		v = readl(gate[i].reg);
		if ((v & gate[i].mask) != gate[i].want) {
			dev_err(p->dev, "panel gate FAIL: %s = 0x%08x\n",
				gate[i].name, v);
			return -EPERM;
		}
	}
	v = readl(p->dma + DMA_IN_CTRL_0);
	format = FIELD_GET(IN_CTRL_FORMAT, v);
	if (format != FORMAT_ARGB8888 && format != FORMAT_XRGB8888) {
		dev_err(p->dev, "panel gate FAIL: dma1_in_ctrl_0 = 0x%08x\n", v);
		return -EPERM;
	}

	te = readl(p->main + DECON_HW_TE_CNT);
	msleep(100);
	if (te == (u16)readl(p->main + DECON_HW_TE_CNT)) {
		dev_err(p->dev, "panel gate FAIL: no TE, turn the panel on first (bl_power 0)\n");
		return -EAGAIN;
	}
	dev_info(p->dev, "panel gate PASS, dma1_in_ctrl_0 0x%08x\n", v);

	return 0;
}

/* Panel sleep and wake, through the backlight device. All may sleep. */

static void panel_backlight_put(void *data)
{
	struct backlight_device *bl = data;

	put_device(&bl->dev);
}

static int panel_backlight_get(struct p3s_panel *p)
{
	p->bl = backlight_device_get_by_name(PANEL_BACKLIGHT);
	if (!p->bl) {
		dev_warn(p->dev, "panel: no %s, DPMS off leaves the panel lit and black\n",
			 PANEL_BACKLIGHT);
		return 0;
	}

	return devm_add_action_or_reset(p->dev, panel_backlight_put, p->bl);
}

/* Wake a panel that is asleep, and wait for its TE to come back. */
static void panel_wake(struct p3s_panel *p)
{
	u32 te, v;
	int ret;

	if (!p->bl || !backlight_is_blank(p->bl))
		return;
	te = readl(p->main + DECON_HW_TE_CNT);
	ret = backlight_enable(p->bl);
	if (ret)
		dev_warn(p->dev, "panel: wake failed: %d\n", ret);
	/* brightness 0 keeps the panel asleep: not an error here */
	if (read_poll_timeout(readl, v, (u16)v != (u16)te, 1000, TE_WAIT_US,
			      false, p->main + DECON_HW_TE_CNT))
		dev_warn(p->dev, "panel: no TE after wake (brightness 0?)\n");
	else
		dev_info(p->dev, "panel: awake\n");
}

static void panel_sleep(struct p3s_panel *p)
{
	int ret;

	if (!p->bl)
		return;
	ret = backlight_disable(p->bl);
	if (ret)
		dev_warn(p->dev, "panel: sleep failed: %d\n", ret);
	else
		dev_info(p->dev, "panel: asleep\n");
}

/* Flip event; all under drm->event_lock */

static void panel_event_send(struct p3s_panel *p)
{
	if (!p->event)
		return;
	drm_crtc_send_vblank_event(&p->crtc, p->event);
	p->event = NULL;
	drm_crtc_vblank_put(&p->crtc);
}

static bool panel_latched(struct p3s_panel *p, u32 addr)
{
	return !(readl(p->main + DECON_SHD_REQ) & SHD_REQ_WIN2) &&
	       readl(p->dma + DMA_LATCHED + DMA_BASE) == addr;
}

static irqreturn_t panel_irq(int irq, void *data)
{
	struct p3s_panel *p = data;
	unsigned long now = jiffies;
	unsigned long flags;

	/*
	 * Counted before the pending check: a level interrupt that does not
	 * drop, whatever raises it, would hang the CPU.
	 */
	if (now != p->storm_jiffy) {
		p->storm_jiffy = now;
		p->storm_count = 0;
	}
	if (++p->storm_count > STORM_PER_JIFFY) {
		p->stormed = true;
		disable_irq_nosync(irq);
		dev_err(p->dev, "panel: interrupt storm, frame interrupt off\n");
		return IRQ_HANDLED;
	}

	if (!(readl(p->main + DECON_INT_PEND) & INT_FRAME_START))
		return IRQ_NONE;
	panel_write(p->main + DECON_INT_PEND, INT_FRAME_START);
	WRITE_ONCE(p->irqs, p->irqs + 1);

	drm_crtc_handle_vblank(&p->crtc);

	spin_lock_irqsave(&p->crtc.dev->event_lock, flags);
	if (p->event && panel_latched(p, p->base))
		panel_event_send(p);
	spin_unlock_irqrestore(&p->crtc.dev->event_lock, flags);

	return IRQ_HANDLED;
}

/*
 * No frame start (panel asleep, a storm): report vblanks from here, and do not
 * leave a commit waiting. The buffers stay held whatever this reports.
 */
static void panel_watchdog(struct timer_list *t)
{
	struct p3s_panel *p = timer_container_of(p, t, watchdog);
	unsigned long flags;

	if (READ_ONCE(p->irqs) == p->irqs_seen)
		drm_crtc_handle_vblank(&p->crtc);
	p->irqs_seen = READ_ONCE(p->irqs);

	spin_lock_irqsave(&p->crtc.dev->event_lock, flags);
	if (p->event &&
	    time_after(jiffies, p->event_jiffies +
				msecs_to_jiffies(FLIP_TIMEOUT_MS))) {
		if (!panel_latched(p, p->base)) {
			dev_warn_ratelimited(p->dev, "panel: 0x%08x not latched after %u ms, latched 0x%08x\n",
					     p->base, FLIP_TIMEOUT_MS,
					     readl(p->dma + DMA_LATCHED + DMA_BASE));
			/* a sleeping panel keeps the trigger on: no-op then */
			panel_trigger_heal(p);
		}
		panel_event_send(p);
	}
	spin_unlock_irqrestore(&p->crtc.dev->event_lock, flags);

	mod_timer(&p->watchdog, jiffies + msecs_to_jiffies(WATCHDOG_MS));
}

/* Step 1 to 3 */

int p3s_panel_hw_init(struct p3s_panel *p, struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	int ret;

	p->dev = dev;
	p->base = SPLASH_BASE;
	timer_setup(&p->watchdog, panel_watchdog, 0);

	ret = panel_domains_hold(p);
	if (ret)
		return ret;
	ret = devm_clk_bulk_get_all_enabled(dev, &p->clks);
	if (ret != NUM_CLKS)
		return dev_err_probe(dev, ret < 0 ? ret : -EINVAL,
				     "clocks: %d, want %d\n", ret, NUM_CLKS);
	p->num_clks = ret;
	ret = dma_set_mask_and_coherent(dev, DMA_BIT_MASK(32));
	if (ret)
		return ret;

	p->main = panel_map(pdev, "main", DECON_INT_PEND + 4);
	p->win = panel_map(pdev, "win", WIN2_END + 4);
	p->wincon = panel_map(pdev, "wincon", WINCON2 + 4);
	p->dma = panel_map(pdev, "dma", DMA_LATCHED + DMA_BASE + 4);
	if (!p->main || !p->win || !p->wincon || !p->dma)
		return dev_err_probe(dev, -ENODEV, "panel registers\n");
	ret = panel_backlight_get(p);
	if (ret)
		return ret;
	ret = panel_gate(p);
	if (ret)
		return ret;

	ret = platform_get_irq_byname(pdev, "frame-start");
	if (ret < 0)
		return ret;
	p->irq = ret;

	ret = devm_request_irq(dev, p->irq, panel_irq, IRQF_NO_AUTOEN,
			       "p3s-panel-frame-start", p);
	if (ret)
		return dev_err_probe(dev, ret, "frame start interrupt %d\n",
				     p->irq);

	return 0;
}

/* Step 4 */

/* A buffer of the size userspace will ask for, contiguous and below 4 GiB. */
static int panel_test_alloc(struct drm_device *drm)
{
	struct drm_gem_dma_object *obj;
	phys_addr_t phys;
	int ret = 0;

	obj = drm_gem_dma_create(drm, PANEL_BYTES);
	if (IS_ERR(obj)) {
		drm_err(drm, "panel: no %u bytes of contiguous memory: %ld\n",
			PANEL_BYTES, PTR_ERR(obj));
		return PTR_ERR(obj);
	}
	phys = is_vmalloc_addr(obj->vaddr) ?
	       page_to_phys(vmalloc_to_page(obj->vaddr)) :
	       virt_to_phys(obj->vaddr);
	if (phys != obj->dma_addr || obj->dma_addr > U32_MAX - PANEL_BYTES) {
		drm_err(drm, "panel: DMA address %pad, physical %pa\n",
			&obj->dma_addr, &phys);
		ret = -EIO;
	}
	drm_gem_object_put(&obj->base);

	return ret;
}

int p3s_panel_takeover(struct p3s_panel *p, struct drm_device *drm)
{
	void *splash;
	int ret;

	ret = panel_test_alloc(drm);
	if (ret)
		return ret;
	splash = devm_memremap(p->dev, SPLASH_BASE, PANEL_BYTES, MEMREMAP_WC);
	if (IS_ERR(splash))
		return PTR_ERR(splash);
	p->splash = splash;
	/* again: the panel may have gone to sleep since step 2 */
	ret = panel_gate(p);
	if (ret)
		return ret;
	/* nothing latches without it, and the gate does not need it */
	panel_trigger_heal(p);
	p->in_ctrl = readl(p->dma + DMA_IN_CTRL_0);
	p->src_size = readl(p->dma + DMA_SRC_SIZE);
	p->src_offset = readl(p->dma + DMA_SRC_OFFSET);
	p->img_size = readl(p->dma + DMA_IMG_SIZE);

	/*
	 * A second enable that nothing undoes: DECON0 keeps scanning after a
	 * failed probe or rmmod, so its clocks must outlive the binding.
	 */
	ret = clk_bulk_prepare_enable(p->num_clks, p->clks);
	if (ret)
		return ret;

	dev_info(p->dev, "panel: removing simpledrm, a failure from here on needs a reboot\n");
	ret = aperture_remove_conflicting_devices(SPLASH_BASE, PANEL_BYTES,
						  "p3s-dpkms");
	if (ret) {
		clk_bulk_disable_unprepare(p->num_clks, p->clks);
		return ret;
	}
	p->taken = true;

	return 0;
}

/* Buffers */

static void panel_hold(struct p3s_panel *p, struct drm_gem_object *obj,
		       u32 addr)
{
	int i, free = -1;

	for (i = 0; i < P3S_PANEL_HELD; i++) {
		if (p->held[i].obj == obj && p->held[i].addr == addr)
			return;
		if (!p->held[i].obj)
			free = i;
	}
	/* panel_release() leaves at most two, so there is room */
	if (drm_WARN_ON(p->crtc.dev, free < 0))
		return;
	drm_gem_object_get(obj);
	p->held[free].obj = obj;
	p->held[free].addr = addr;
}

/*
 * The DMA reads the latched address and can next take only the requested one:
 * every other buffer is free to go.
 */
static void panel_release(struct p3s_panel *p, u32 requested)
{
	u32 latched = readl(p->dma + DMA_LATCHED + DMA_BASE);
	int i;

	for (i = 0; i < P3S_PANEL_HELD; i++) {
		if (!p->held[i].obj || p->held[i].addr == latched ||
		    p->held[i].addr == requested)
			continue;
		drm_gem_object_put(p->held[i].obj);
		p->held[i].obj = NULL;
	}
}

/* Under drm->event_lock. */
static void panel_flip(struct p3s_panel *p, u32 ctrl, u32 src_size,
		       u32 src_offset, u32 img_size, u32 addr)
{
	/* the pixels are in write-combine memory */
	wmb();
	panel_write(p->dma + DMA_IN_CTRL_0, ctrl);
	panel_write(p->dma + DMA_SRC_SIZE, src_size);
	panel_write(p->dma + DMA_SRC_OFFSET, src_offset);
	panel_write(p->dma + DMA_IMG_SIZE, img_size);
	panel_write(p->dma + DMA_BASE, addr);
	panel_write(p->main + DECON_SHD_REQ, SHD_REQ_WIN2);
	p->base = addr;
	p->parked = false;
}

/*
 * Black splash, with the geometry it was found with. The buffers are released
 * only if that latched; a sleeping panel keeps them. Nothing to do if the
 * splash is latched already.
 */
static void panel_park(struct p3s_panel *p)
{
	unsigned long flags;
	bool latched;
	int err;

	if (p->parked)
		return;

	/* what was on the screen: the only trace of it after this */
	dev_info(p->dev, "panel: parking, latched base 0x%08x in_ctrl_0 0x%08x\n",
		 readl(p->dma + DMA_LATCHED + DMA_BASE),
		 readl(p->dma + DMA_LATCHED + DMA_IN_CTRL_0));
	memset(p->splash, 0, PANEL_BYTES);

	spin_lock_irqsave(&p->crtc.dev->event_lock, flags);
	panel_flip(p, p->in_ctrl, p->src_size, p->src_offset, p->img_size,
		   SPLASH_BASE);
	spin_unlock_irqrestore(&p->crtc.dev->event_lock, flags);

	err = read_poll_timeout(panel_latched, latched, latched, 1000, LATCH_US,
				false, p, SPLASH_BASE);
	if (err) {
		dev_err(p->dev, "panel: splash not latched (latched 0x%08x), keeping the buffers\n",
			readl(p->dma + DMA_LATCHED + DMA_BASE));
		return;
	}
	p->parked = true;
	dev_info(p->dev, "panel: splash latched\n");
	panel_release(p, SPLASH_BASE);
}

/* Frame interrupt and vblank */

static void panel_start(struct p3s_panel *p)
{
	if (p->running)
		return;
	/* before the first flip of this run: the latch needs TE */
	panel_wake(p);
	panel_trigger_heal(p);
	p->running = true;
	panel_write(p->main + DECON_INT_PEND, INT_FRAME_START);
	if (!p->stormed)
		enable_irq(p->irq);
	drm_crtc_vblank_on(&p->crtc);
	p->irqs_seen = READ_ONCE(p->irqs);
	mod_timer(&p->watchdog, jiffies + msecs_to_jiffies(WATCHDOG_MS));
}

static void panel_stop(struct p3s_panel *p)
{
	unsigned long flags;

	if (!p->running)
		return;
	p->running = false;
	timer_delete_sync(&p->watchdog);
	/* after a storm the handler has disabled it already */
	if (!p->stormed)
		disable_irq(p->irq);
	spin_lock_irqsave(&p->crtc.dev->event_lock, flags);
	panel_event_send(p);
	spin_unlock_irqrestore(&p->crtc.dev->event_lock, flags);
	drm_crtc_vblank_off(&p->crtc);
}

/* Plane */

static u32 panel_fb_addr(struct drm_framebuffer *fb)
{
	struct drm_gem_dma_object *obj;

	obj = to_drm_gem_dma_obj(drm_gem_fb_get_obj(fb, 0));

	return lower_32_bits(obj->dma_addr + fb->offsets[0]);
}

static int panel_plane_atomic_check(struct drm_plane *plane,
				    struct drm_atomic_commit *state)
{
	struct drm_plane_state *new_state =
		drm_atomic_get_new_plane_state(state, plane);
	struct drm_crtc_state *crtc_state = NULL;
	struct drm_framebuffer *fb = new_state->fb;
	struct drm_gem_dma_object *obj;
	u64 addr;
	int ret;

	if (new_state->crtc)
		crtc_state = drm_atomic_get_new_crtc_state(state,
							   new_state->crtc);

	ret = drm_atomic_helper_check_plane_state(new_state, crtc_state,
						  DRM_PLANE_NO_SCALING,
						  DRM_PLANE_NO_SCALING,
						  false, false);
	if (ret || !new_state->visible)
		return ret;

	/* the whole screen from the top left corner of the buffer */
	if (new_state->src_x || new_state->src_y ||
	    new_state->src_w != P3S_PANEL_WIDTH << 16 ||
	    new_state->src_h != P3S_PANEL_HEIGHT << 16 ||
	    new_state->crtc_x || new_state->crtc_y ||
	    new_state->crtc_w != P3S_PANEL_WIDTH ||
	    new_state->crtc_h != P3S_PANEL_HEIGHT)
		return -EINVAL;
	/* SRC_SIZE takes the pitch in pixels, in 14 bits */
	if (fb->pitches[0] < PANEL_PITCH || fb->pitches[0] % 4 ||
	    fb->pitches[0] / 4 > 0x3fff)
		return -EINVAL;
	obj = to_drm_gem_dma_obj(drm_gem_fb_get_obj(fb, 0));
	addr = (u64)obj->dma_addr + fb->offsets[0];
	if (addr % 16 ||
	    addr + (u64)fb->pitches[0] * P3S_PANEL_HEIGHT > U32_MAX)
		return -EINVAL;

	return 0;
}

static void panel_plane_atomic_update(struct drm_plane *plane,
				      struct drm_atomic_commit *state)
{
	struct p3s_panel *p = container_of(plane, struct p3s_panel, plane);
	struct drm_plane_state *new_state =
		drm_atomic_get_new_plane_state(state, plane);
	struct drm_framebuffer *fb = new_state->fb;
	unsigned long flags;
	u32 addr, ctrl;
	int idx;

	if (!fb || !new_state->visible)
		return;
	if (!drm_dev_enter(plane->dev, &idx))
		return;

	/* DPMS off keeps the plane on its CRTC, which parked the pipe */
	if (!p->running)
		goto out;

	addr = panel_fb_addr(fb);
	ctrl = p->in_ctrl & ~IN_CTRL_FORMAT;
	ctrl |= FIELD_PREP(IN_CTRL_FORMAT, FORMAT_XRGB8888);
	panel_hold(p, drm_gem_fb_get_obj(fb, 0), addr);

	spin_lock_irqsave(&plane->dev->event_lock, flags);
	panel_flip(p, ctrl, P3S_PANEL_HEIGHT << 16 | fb->pitches[0] / 4, 0,
		   PANEL_SIZE_REG, addr);
	spin_unlock_irqrestore(&plane->dev->event_lock, flags);

	panel_release(p, addr);
out:
	drm_dev_exit(idx);
}

/* Not under drm_dev_enter(): this must still run during driver removal. */
static void panel_plane_atomic_disable(struct drm_plane *plane,
				       struct drm_atomic_commit *state)
{
	struct p3s_panel *p = container_of(plane, struct p3s_panel, plane);

	/* with the CRTC off, its atomic_disable has done this */
	if (p->running)
		panel_park(p);
}

static const struct drm_plane_helper_funcs panel_plane_helper_funcs = {
	.atomic_check	= panel_plane_atomic_check,
	.atomic_update	= panel_plane_atomic_update,
	.atomic_disable	= panel_plane_atomic_disable,
};

static const struct drm_plane_funcs panel_plane_funcs = {
	.update_plane		= drm_atomic_helper_update_plane,
	.disable_plane		= drm_atomic_helper_disable_plane,
	.destroy		= drm_plane_cleanup,
	.reset			= drm_atomic_helper_plane_reset,
	.atomic_duplicate_state	= drm_atomic_helper_plane_duplicate_state,
	.atomic_destroy_state	= drm_atomic_helper_plane_destroy_state,
};

/* CRTC */

static enum drm_mode_status
panel_crtc_mode_valid(struct drm_crtc *crtc,
		      const struct drm_display_mode *mode)
{
	return mode->hdisplay == P3S_PANEL_WIDTH &&
	       mode->vdisplay == P3S_PANEL_HEIGHT ? MODE_OK : MODE_BAD;
}

static int panel_crtc_atomic_check(struct drm_crtc *crtc,
				   struct drm_atomic_commit *state)
{
	struct drm_crtc_state *new_state =
		drm_atomic_get_new_crtc_state(state, crtc);

	if (!new_state->enable)
		return 0;

	return drm_atomic_helper_check_crtc_primary_plane(new_state);
}

/*
 * The commit tail updates planes before it enables CRTCs (the DP pipe needs
 * that order), so the panel is started here, ahead of its first flip.
 */
static void panel_crtc_atomic_begin(struct drm_crtc *crtc,
				    struct drm_atomic_commit *state)
{
	struct p3s_panel *p = container_of(crtc, struct p3s_panel, crtc);
	struct drm_crtc_state *new_state =
		drm_atomic_get_new_crtc_state(state, crtc);
	int idx;

	if (!new_state->active || !drm_dev_enter(crtc->dev, &idx))
		return;
	panel_start(p);
	drm_dev_exit(idx);
}

/* After the plane: hold the event until the frame interrupt sees the latch. */
static void panel_crtc_atomic_flush(struct drm_crtc *crtc,
				    struct drm_atomic_commit *state)
{
	struct p3s_panel *p = container_of(crtc, struct p3s_panel, crtc);
	struct drm_crtc_state *new_state =
		drm_atomic_get_new_crtc_state(state, crtc);
	struct drm_pending_vblank_event *event = new_state->event;

	if (!event)
		return;
	new_state->event = NULL;

	spin_lock_irq(&crtc->dev->event_lock);
	/* none is left: the commit before waited for its event */
	panel_event_send(p);
	if (p->running && !drm_crtc_vblank_get(crtc)) {
		p->event = event;
		p->event_jiffies = jiffies;
	} else {
		drm_crtc_send_vblank_event(crtc, event);
	}
	spin_unlock_irq(&crtc->dev->event_lock);
}

/*
 * Parked here and not by the plane, whose hook runs later: the latch has to
 * happen before the panel sleeps. A modeset that leaves the CRTC on parks too,
 * but must not put the panel through a sleep and wake.
 *
 * Not under drm_dev_enter(): this must still run during driver removal.
 */
static void panel_crtc_atomic_disable(struct drm_crtc *crtc,
				      struct drm_atomic_commit *state)
{
	struct p3s_panel *p = container_of(crtc, struct p3s_panel, crtc);
	struct drm_crtc_state *new_state =
		drm_atomic_get_new_crtc_state(state, crtc);
	bool off = !new_state->active;

	if (!p->running)
		return;
	/* userspace may have put it to sleep through bl_power */
	if (off)
		panel_wake(p);
	panel_park(p);
	panel_stop(p);
	if (off)
		panel_sleep(p);
}

/* The interrupt is on while the CRTC is: flips need it too. */
static int panel_crtc_enable_vblank(struct drm_crtc *crtc)
{
	return 0;
}

static void panel_crtc_disable_vblank(struct drm_crtc *crtc)
{
}

static const struct drm_crtc_helper_funcs panel_crtc_helper_funcs = {
	.mode_valid	= panel_crtc_mode_valid,
	.atomic_check	= panel_crtc_atomic_check,
	.atomic_begin	= panel_crtc_atomic_begin,
	.atomic_flush	= panel_crtc_atomic_flush,
	.atomic_disable	= panel_crtc_atomic_disable,
};

static const struct drm_crtc_funcs panel_crtc_funcs = {
	.reset			= drm_atomic_helper_crtc_reset,
	.destroy		= drm_crtc_cleanup,
	.set_config		= drm_atomic_helper_set_config,
	.page_flip		= drm_atomic_helper_page_flip,
	.atomic_duplicate_state	= drm_atomic_helper_crtc_duplicate_state,
	.atomic_destroy_state	= drm_atomic_helper_crtc_destroy_state,
	.enable_vblank		= panel_crtc_enable_vblank,
	.disable_vblank		= panel_crtc_disable_vblank,
};

/* Encoder and connector */

static const struct drm_encoder_funcs panel_encoder_funcs = {
	.destroy = drm_encoder_cleanup,
};

static int panel_connector_get_modes(struct drm_connector *connector)
{
	/* command mode: no blanking to describe, 60 Hz from the TE rate */
	static const struct drm_display_mode native = {
		DRM_MODE("1440x3200",
			 DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED,
			 276480, 1440, 1440, 1440, 1440, 0,
			 3200, 3200, 3200, 3200, 0, 0),
		.width_mm = 71,
		.height_mm = 158,
	};
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(connector->dev, &native);
	if (!mode)
		return 0;
	drm_mode_probed_add(connector, mode);
	connector->display_info.width_mm = native.width_mm;
	connector->display_info.height_mm = native.height_mm;

	return 1;
}

static const struct drm_connector_helper_funcs panel_connector_helper_funcs = {
	.get_modes = panel_connector_get_modes,
};

static const struct drm_connector_funcs panel_connector_funcs = {
	.fill_modes		= drm_helper_probe_single_connector_modes,
	.destroy		= drm_connector_cleanup,
	.reset			= drm_atomic_helper_connector_reset,
	.atomic_duplicate_state	= drm_atomic_helper_connector_duplicate_state,
	.atomic_destroy_state	= drm_atomic_helper_connector_destroy_state,
};

/* drm_atomic_helper_commit_tail(), waiting for the flips, not for vblanks */
static void panel_commit_tail(struct drm_atomic_commit *state)
{
	struct drm_device *dev = state->dev;

	drm_atomic_helper_commit_modeset_disables(dev, state);
	drm_atomic_helper_commit_planes(dev, state, 0);
	drm_atomic_helper_commit_modeset_enables(dev, state);
	drm_atomic_helper_fake_vblank(state);
	drm_atomic_helper_commit_hw_done(state);
	drm_atomic_helper_wait_for_flip_done(dev, state);
	drm_atomic_helper_cleanup_planes(dev, state);
}

const struct drm_mode_config_helper_funcs p3s_panel_mode_config_helpers = {
	.atomic_commit_tail = panel_commit_tail,
};

int p3s_panel_crtc_init(struct p3s_panel *p, struct drm_device *drm)
{
	static const u32 formats[] = { DRM_FORMAT_XRGB8888 };
	static const u64 modifiers[] = {
		DRM_FORMAT_MOD_LINEAR,
		DRM_FORMAT_MOD_INVALID
	};
	int ret;

	ret = drm_universal_plane_init(drm, &p->plane, 0, &panel_plane_funcs,
				       formats, ARRAY_SIZE(formats), modifiers,
				       DRM_PLANE_TYPE_PRIMARY, NULL);
	if (ret)
		return ret;
	drm_plane_helper_add(&p->plane, &panel_plane_helper_funcs);
	drm_plane_enable_fb_damage_clips(&p->plane);

	ret = drm_crtc_init_with_planes(drm, &p->crtc, &p->plane, NULL,
					&panel_crtc_funcs, NULL);
	if (ret)
		return ret;
	drm_crtc_helper_add(&p->crtc, &panel_crtc_helper_funcs);

	return 0;
}

int p3s_panel_output_init(struct p3s_panel *p, struct drm_device *drm)
{
	int ret;

	ret = drm_encoder_init(drm, &p->encoder, &panel_encoder_funcs,
			       DRM_MODE_ENCODER_DSI, NULL);
	if (ret)
		return ret;
	p->encoder.possible_crtcs = drm_crtc_mask(&p->crtc);

	ret = drm_connector_init(drm, &p->connector, &panel_connector_funcs,
				 DRM_MODE_CONNECTOR_DSI);
	if (ret)
		return ret;
	drm_connector_helper_add(&p->connector, &panel_connector_helper_funcs);
	if (strcmp(p->connector.name, "DSI-1"))
		drm_warn(drm, "panel connector is %s: simpledrm's had not been freed\n",
			 p->connector.name);

	return drm_connector_attach_encoder(&p->connector, &p->encoder);
}

void p3s_panel_remove(struct p3s_panel *p)
{
	/* the shutdown commit did this, unless it failed or never ran */
	panel_stop(p);
	/* leave it awake: the screen shows something, and a reload needs TE */
	panel_wake(p);
	panel_park(p);
	if (p->parked) {
		memset32(p->splash, UNLOAD_PIXEL,
			 P3S_PANEL_WIDTH * UNLOAD_ROWS);
		wmb();	/* write-combine memory */
		dev_info(p->dev, "panel: unloaded, blue bar at the top; insmod again to get the panel back\n");
	}
}
