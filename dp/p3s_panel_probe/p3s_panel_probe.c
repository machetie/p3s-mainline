// SPDX-License-Identifier: GPL-2.0-only
/*
 * Probe of the running Exynos 2100 panel pipe (DECON0, window 2, DMA
 * channel 1). One debugfs file per register, one 32-bit read per file read.
 * Loading the module touches no register. The only register writes are the
 * reg_write() calls, all made on request through the "irq" and "flip" files.
 *
 * The display blocks are clocked and powered by simpledrm's hold on the
 * framebuffer node, so every read is refused unless that driver is bound.
 */

#include <linux/debugfs.h>
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/jiffies.h>
#include <linux/kstrtox.h>
#include <linux/ktime.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include <linux/workqueue.h>

#define DECON0_BASE		0x19f00000
#define DECON0_SIZE		0x100
#define DECON0_GLOBAL_CON	0x19f00020
#define DECON0_TRIG_CON		0x19f00030
#define DECON0_HW_TE_CNT	0x19f00038
#define DECON0_SHD_REQ		0x19f00050
#define DECON0_INT_EN		0x19f00060
#define DECON0_INT_PEND		0x19f00070
#define WINCON2			0x19f32000
#define WIN2_START		0x19f1200c
#define WIN2_END		0x19f12010
#define DMA1			0x19cb1000
#define DMA_LATCHED		0x400

#define SPLASH_BASE		0xfa000000
#define PANEL_SRC		0x0c8005a0	/* 3200 << 16 | 1440 */
#define PANEL_END		0x0c7f059f	/* 3199 << 16 | 1439 */

/*
 * GLOBAL_CON of the running panel: EN_F, EN, RUN, command mode. Bit 5 is left
 * out: it was seen both set (0x133, boot) and clear (0x113), so it is taken to
 * be the idle status.
 */
#define GLOBAL_STATUS_IDLE	BIT(5)
#define GLOBAL_WANT		0x113

/* bit 0 is the global enable; INT_PEND uses the same frame bits */
#define INT_EN_ALL		BIT(0)
#define INT_FRAME_START		BIT(12)
#define INT_FRAME_DONE		BIT(13)

#define SPI_FRAME_START		250
#define SPI_FRAME_DONE		249

#define STORM_PER_JIFFY		50
#define SHD_REQ_WIN2		BIT(2)
#define LATCH_MS		100

#define PANEL_W			1440
#define PANEL_H			3200
#define PANEL_PITCH		(PANEL_W * 4)
#define PANEL_BYTES		(PANEL_PITCH * PANEL_H)	/* 18432000 */
#define PANEL_BORDER		8
#define RUN_MAX_SECONDS		10

enum kind {
	RAW, GLOBAL, TRIG, SHD, INT, WINCON, XY_POS, XY_SIZE, CTRL, BASE,
};

struct peek {
	const char *name;
	u32 addr;
	enum kind kind;
};

/* In the order to read them: the best proven first. */
static const struct peek peeks[] = {
	{ "global_con",		DECON0_GLOBAL_CON,	GLOBAL },
	{ "trig_con",		DECON0_TRIG_CON,	TRIG },
	{ "hw_te_cnt",		DECON0_HW_TE_CNT,	RAW },
	{ "shd_req",		DECON0_SHD_REQ,		SHD },
	{ "int_en",		DECON0_INT_EN,		INT },
	{ "int_pend",		DECON0_INT_PEND,	INT },
	{ "wincon2",		WINCON2,		WINCON },
	{ "win2_start",		WIN2_START,		XY_POS },
	{ "win2_end",		WIN2_END,		XY_POS },
	{ "dma1_enable",	DMA1 + 0x00,		RAW },
	{ "dma1_in_ctrl_0",	DMA1 + 0x08,		CTRL },
	{ "dma1_src_size",	DMA1 + 0x10,		XY_SIZE },
	{ "dma1_src_offset",	DMA1 + 0x14,		XY_POS },
	{ "dma1_img_size",	DMA1 + 0x18,		XY_SIZE },
	{ "dma1_base",		DMA1 + 0x40,		BASE },
	{ "dma1_latched_in_ctrl_0",  DMA1 + DMA_LATCHED + 0x08, CTRL },
	{ "dma1_latched_src_size",   DMA1 + DMA_LATCHED + 0x10, XY_SIZE },
	{ "dma1_latched_src_offset", DMA1 + DMA_LATCHED + 0x14, XY_POS },
	{ "dma1_latched_img_size",   DMA1 + DMA_LATCHED + 0x18, XY_SIZE },
	{ "dma1_latched_base",	DMA1 + DMA_LATCHED + 0x40, BASE },
};

static struct platform_device *fbdev_pdev;
static struct dentry *dir;

/* one run at a time; also guards the result texts */
static DEFINE_MUTEX(run_lock);

/* Under device_lock(), which keeps simpledrm, its clocks and domains bound. */
static bool simpledrm_bound(void)
{
	struct device *dev = &fbdev_pdev->dev;

	return dev->driver && !strcmp(dev->driver->name, "simple-framebuffer");
}

/* Under device_lock(). The address is logged first, so that a hang names it. */
static int reg_read_locked(const char *name, u32 addr, u32 *val)
{
	void __iomem *va;

	if (!simpledrm_bound()) {
		pr_err("%s: simpledrm is not bound, not reading\n", name);
		return -ENODEV;
	}
	va = ioremap(addr, 4);
	if (!va)
		return -ENOMEM;
	pr_info("read %s at %08x\n", name, addr);
	*val = readl(va);
	pr_info("read %s at %08x = %08x\n", name, addr, *val);
	iounmap(va);

	return 0;
}

static int reg_read(const char *name, u32 addr, u32 *val)
{
	int ret;

	device_lock(&fbdev_pdev->dev);
	ret = reg_read_locked(name, addr, val);
	device_unlock(&fbdev_pdev->dev);

	return ret;
}

/* The only place this module writes a register. */
static void reg_write(void __iomem *va, u32 val)
{
	writel(val, va);
}

static const char *fmt_name(u32 fmt)
{
	static const char * const n[] = {
		"ARGB8888", "ABGR8888", "RGBA8888", "BGRA8888",
		"XRGB8888", "XBGR8888", "RGBX8888", "BGRX8888",
	};

	return fmt < ARRAY_SIZE(n) ? n[fmt] : "not 32-bit RGB";
}

static void decode(struct seq_file *s, enum kind kind, u32 v)
{
	u32 lo = v & 0x3fff, hi = (v >> 16) & 0x3fff;

	switch (kind) {
	case GLOBAL:
		seq_printf(s, " en_f %u en %u run %u cmd_mode %u",
			   !!(v & BIT(0)), !!(v & BIT(1)), !!(v & BIT(4)),
			   !!(v & BIT(8)));
		break;
	case TRIG:
		seq_printf(s, " hw_trig_en %u hw_trig_mask %u",
			   !!(v & BIT(0)), !!(v & BIT(4)));
		break;
	case SHD:
		seq_printf(s, " global %u cmp %u windows 0x%04x",
			   !!(v & BIT(31)), !!(v & BIT(20)), v & 0xffff);
		break;
	case INT:
		seq_printf(s, " bit0 %u frame_start %u frame_done %u",
			   !!(v & BIT(0)), !!(v & BIT(12)), !!(v & BIT(13)));
		break;
	case WINCON:
		seq_printf(s, " win_en %u dma_channel %u",
			   !!(v & BIT(0)), (v >> 4) & 0xf);
		break;
	case XY_POS:
		seq_printf(s, " x %u y %u", lo, hi);
		break;
	case XY_SIZE:
		seq_printf(s, " %ux%u", lo, hi);
		break;
	case CTRL:
		seq_printf(s, " format %u (%s)", (v >> 8) & 0x3f,
			   fmt_name((v >> 8) & 0x3f));
		break;
	case BASE:
		seq_puts(s, v == SPLASH_BASE ? " (splash)" : " (not splash)");
		break;
	case RAW:
		break;
	}
}

static int reg_show(struct seq_file *s, void *unused)
{
	const struct peek *p = s->private;
	u32 v;
	int ret = reg_read(p->name, p->addr, &v);

	if (ret)
		return ret;

	seq_printf(s, "0x%08x = 0x%08x", p->addr, v);
	decode(s, p->kind, v);
	seq_putc(s, '\n');

	return 0;
}
DEFINE_SHOW_ATTRIBUTE(reg);

static int te_rate_show(struct seq_file *s, void *unused)
{
	u32 a, b;
	int ret;

	ret = reg_read("te_rate", DECON0_HW_TE_CNT, &a);
	if (ret)
		return ret;
	msleep(1000);
	ret = reg_read("te_rate", DECON0_HW_TE_CNT, &b);
	if (ret)
		return ret;

	seq_printf(s, "0x%08x -> 0x%08x: delta %u in about 1 s\n", a, b, b - a);

	return 0;
}
DEFINE_SHOW_ATTRIBUTE(te_rate);

/* Under device_lock(). -EPERM and the failing register in name and val. */
static int gate_check(const char **name, u32 *val)
{
	static const struct {
		const char *name;
		u32 addr, mask, want;
	} gate[] = {
		{ "global_con", DECON0_GLOBAL_CON, (u32)~GLOBAL_STATUS_IDLE,
		  GLOBAL_WANT },
		{ "wincon2", WINCON2, 0xf1, 0x11 },
		{ "win2_end", WIN2_END, ~0, PANEL_END },
		{ "dma1_src_size", DMA1 + 0x10, ~0, PANEL_SRC },
		{ "dma1_base", DMA1 + 0x40, ~0, SPLASH_BASE },
	};
	unsigned int i;
	int ret;

	for (i = 0; i < ARRAY_SIZE(gate); i++) {
		*name = gate[i].name;
		ret = reg_read_locked(gate[i].name, gate[i].addr, val);
		if (ret)
			return ret;
		if ((*val & gate[i].mask) != gate[i].want) {
			pr_info("GATE FAIL: %s = 0x%08x\n", *name, *val);
			return -EPERM;
		}
	}
	pr_info("GATE PASS\n");

	return 0;
}

static int gate_show(struct seq_file *s, void *unused)
{
	const char *name;
	u32 v;
	int ret;

	device_lock(&fbdev_pdev->dev);
	ret = gate_check(&name, &v);
	device_unlock(&fbdev_pdev->dev);

	if (ret && ret != -EPERM)
		return ret;
	if (ret)
		seq_printf(s, "GATE FAIL: %s = 0x%08x\n", name, v);
	else
		seq_puts(s, "GATE PASS\n");

	return 0;
}
DEFINE_SHOW_ATTRIBUTE(gate);

/*
 * Under device_lock(), after gate_check(). A sleeping panel sends no TE, so
 * there is no frame start: no interrupt to count and no latch to wait for.
 */
static int te_check(void)
{
	u32 a, b;
	int ret;

	ret = reg_read_locked("te_before", DECON0_HW_TE_CNT, &a);
	if (ret)
		return ret;
	msleep(100);
	ret = reg_read_locked("te_after", DECON0_HW_TE_CNT, &b);
	if (ret)
		return ret;
	if ((u16)a == (u16)b) {
		pr_err("no TE from the panel: turn it on first (bl_power 0)\n");
		return -EAGAIN;
	}

	return 0;
}

/* The number of seconds written to a run file. */
static int run_seconds(const char __user *ubuf, size_t len, unsigned int *secs)
{
	int ret = kstrtouint_from_user(ubuf, len, 10, secs);

	if (ret)
		return ret;

	return *secs && *secs <= RUN_MAX_SECONDS ? 0 : -EINVAL;
}

/* Frame interrupt count */

struct frame_irq {
	const char *name;
	u32 spi, bit;
	int virq;
	void __iomem *decon;
	void __iomem *dma;	/* frame start only: reads the latched base */
	u32 count, latched;
	unsigned long storm_jiffy;
	unsigned int storm_count;
	bool stormed;
};

static struct frame_irq frame_irqs[] = {
	{ .name = "p3s-panel-frame-start", .spi = SPI_FRAME_START,
	  .bit = INT_FRAME_START },
	{ .name = "p3s-panel-frame-done", .spi = SPI_FRAME_DONE,
	  .bit = INT_FRAME_DONE },
};

static char irq_result[512] = "not run\n";

static irqreturn_t frame_irq_handler(int irq, void *data)
{
	struct frame_irq *f = data;
	unsigned long now = jiffies;

	/*
	 * Counted before the pending check: a level interrupt that does not
	 * drop, whatever raises it, would hang the CPU.
	 */
	if (now != f->storm_jiffy) {
		f->storm_jiffy = now;
		f->storm_count = 0;
	}
	if (++f->storm_count > STORM_PER_JIFFY) {
		f->stormed = true;
		disable_irq_nosync(irq);
		pr_err("%s: interrupt storm, off\n", f->name);
		return IRQ_HANDLED;
	}

	if (!(readl(f->decon + (DECON0_INT_PEND - DECON0_BASE)) & f->bit))
		return IRQ_NONE;
	/* acks this line's bit only */
	reg_write(f->decon + (DECON0_INT_PEND - DECON0_BASE), f->bit);
	f->count++;
	if (f->dma)
		f->latched = readl(f->dma + DMA_LATCHED + 0x40);

	return IRQ_HANDLED;
}

/* No IRQF_SHARED: a line that has an owner gives -EBUSY and is left alone. */
static int frame_irq_request(struct frame_irq *f, struct device_node *gic)
{
	struct of_phandle_args args = {
		.np = gic,
		.args_count = 3,
		.args = { 0 /* GIC_SPI */, f->spi, IRQ_TYPE_LEVEL_HIGH },
	};
	int virq = irq_create_of_mapping(&args);
	int ret;

	if (!virq)
		return -ENXIO;
	ret = request_irq(virq, frame_irq_handler, IRQF_NO_AUTOEN, f->name, f);
	if (ret) {
		pr_err("%s: request_irq %d (SPI %u): %d\n", f->name, virq,
		       f->spi, ret);
		return ret;
	}
	f->virq = virq;

	return 0;
}

/* Under run_lock and device_lock(), the gate passed. */
static int irq_run(unsigned int secs, void __iomem *decon, void __iomem *dma)
{
	void __iomem *int_en = decon + (DECON0_INT_EN - DECON0_BASE);
	void __iomem *int_pend = decon + (DECON0_INT_PEND - DECON0_BASE);
	void __iomem *te = decon + (DECON0_HW_TE_CNT - DECON0_BASE);
	struct device_node *gic;
	u32 saved, want, pend_before;
	u16 te0, te1;
	ktime_t t0;
	s64 ms;
	int i, ret = 0;

	gic = of_find_compatible_node(NULL, NULL, "arm,gic-v3");
	if (!gic)
		return -ENXIO;
	for (i = 0; i < ARRAY_SIZE(frame_irqs); i++) {
		struct frame_irq *f = &frame_irqs[i];

		f->decon = decon;
		f->dma = f->bit == INT_FRAME_START ? dma : NULL;
		f->count = 0;
		f->latched = 0;
		f->storm_count = 0;
		f->stormed = false;
		ret = frame_irq_request(f, gic);
		if (ret)
			goto out_free;
	}

	saved = readl(int_en);
	pend_before = readl(int_pend);
	want = saved | INT_EN_ALL | INT_FRAME_START | INT_FRAME_DONE;
	pr_info("irq: %u s, INT_EN 0x%08x -> 0x%08x, INT_PEND 0x%08x\n",
		secs, saved, want, pend_before);
	if (want != saved)
		reg_write(int_en, want);

	te0 = readl(te);
	t0 = ktime_get();
	for (i = 0; i < ARRAY_SIZE(frame_irqs); i++)
		enable_irq(frame_irqs[i].virq);
	msleep(secs * 1000);
	te1 = readl(te);
	ms = ktime_ms_delta(ktime_get(), t0);

	if (want != saved)
		reg_write(int_en, saved);
	for (i = 0; i < ARRAY_SIZE(frame_irqs); i++)
		disable_irq(frame_irqs[i].virq);

	scnprintf(irq_result, sizeof(irq_result),
		  "ran %lld ms\nframe_start %u%s\nframe_done %u%s\nte_delta %u\n"
		  "latched_base 0x%08x\nint_en before 0x%08x after 0x%08x\n"
		  "int_pend before 0x%08x after 0x%08x\n",
		  ms, frame_irqs[0].count,
		  frame_irqs[0].stormed ? " STORM" : "",
		  frame_irqs[1].count,
		  frame_irqs[1].stormed ? " STORM" : "",
		  (u16)(te1 - te0), frame_irqs[0].latched,
		  saved, readl(int_en), pend_before, readl(int_pend));
	pr_info("irq: frame_start %u frame_done %u te_delta %u\n",
		frame_irqs[0].count, frame_irqs[1].count, (u16)(te1 - te0));

out_free:
	of_node_put(gic);
	for (i = 0; i < ARRAY_SIZE(frame_irqs); i++) {
		if (frame_irqs[i].virq)
			free_irq(frame_irqs[i].virq, &frame_irqs[i]);
		frame_irqs[i].virq = 0;
	}
	if (ret)
		scnprintf(irq_result, sizeof(irq_result), "failed: %d\n", ret);

	return ret;
}

static ssize_t irq_write(struct file *file, const char __user *ubuf,
			 size_t len, loff_t *ppos)
{
	void __iomem *decon, *dma;
	const char *name;
	unsigned int secs;
	u32 v;
	int ret;

	ret = run_seconds(ubuf, len, &secs);
	if (ret)
		return ret;

	mutex_lock(&run_lock);
	device_lock(&fbdev_pdev->dev);
	ret = gate_check(&name, &v);
	if (!ret)
		ret = te_check();
	if (ret) {
		scnprintf(irq_result, sizeof(irq_result), "refused: %d\n", ret);
		goto out_unlock;
	}

	decon = ioremap(DECON0_BASE, DECON0_SIZE);
	dma = ioremap(DMA1, 0x1000);
	ret = decon && dma ? irq_run(secs, decon, dma) : -ENOMEM;
	if (dma)
		iounmap(dma);
	if (decon)
		iounmap(decon);

out_unlock:
	device_unlock(&fbdev_pdev->dev);
	mutex_unlock(&run_lock);

	return ret ? ret : len;
}

static int irq_show(struct seq_file *s, void *unused)
{
	mutex_lock(&run_lock);
	seq_puts(s, irq_result);
	mutex_unlock(&run_lock);

	return 0;
}

static int irq_open(struct inode *inode, struct file *file)
{
	return single_open(file, irq_show, NULL);
}

static const struct file_operations irq_fops = {
	.owner = THIS_MODULE,
	.open = irq_open,
	.read = seq_read,
	.write = irq_write,
	.llseek = seq_lseek,
	.release = single_release,
};

/* One timed flip */

static struct platform_device *dma_pdev;
static void *flip_vaddr;	/* set while DMA1 may still use the buffer */
static dma_addr_t flip_dma;
static char flip_result[512] = "not run\n";

static void flip_restore_work(struct work_struct *work);
static DECLARE_DELAYED_WORK(flip_work, flip_restore_work);

/* Eight vertical bars, a white border and a grey diagonal. Alpha is opaque. */
static int flip_fill(void *vaddr)
{
	static const u32 bars[] = {
		0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff,
		0xff00ffff, 0xffff00ff, 0xffffff00, 0xff000000,
	};
	unsigned int x, y, d;
	u32 *line = kmalloc(PANEL_PITCH, GFP_KERNEL);

	if (!line)
		return -ENOMEM;
	for (y = 0; y < PANEL_H; y++) {
		d = y * (PANEL_W - 1) / (PANEL_H - 1);
		for (x = 0; x < PANEL_W; x++) {
			if (x < PANEL_BORDER || x >= PANEL_W - PANEL_BORDER ||
			    y < PANEL_BORDER || y >= PANEL_H - PANEL_BORDER)
				line[x] = 0xffffffff;
			else if (x + 4 >= d && x < d + 4)
				line[x] = 0xff808080;
			else
				line[x] = bars[x / (PANEL_W / ARRAY_SIZE(bars))];
		}
		memcpy(vaddr + y * PANEL_PITCH, line, PANEL_PITCH);
	}
	kfree(line);

	return 0;
}

/*
 * Under device_lock() with simpledrm bound. The only two writes of a flip.
 * Done once the request bit has cleared and the latched copy reads addr.
 */
static int flip_to(void __iomem *decon, void __iomem *dma, u32 addr)
{
	void __iomem *shd = decon + (DECON0_SHD_REQ - DECON0_BASE);
	ktime_t end;
	u32 req, latched;

	reg_write(dma + 0x40, addr);
	reg_write(shd, SHD_REQ_WIN2);

	end = ktime_add_ms(ktime_get(), LATCH_MS);
	for (;;) {
		bool late = ktime_after(ktime_get(), end);

		req = readl(shd);
		latched = readl(dma + DMA_LATCHED + 0x40);
		if (!(req & SHD_REQ_WIN2) && latched == addr) {
			pr_info("flip: latched 0x%08x\n", addr);
			return 0;
		}
		if (late)
			break;
		usleep_range(500, 1000);
	}
	pr_err("flip: no latch of 0x%08x: latched 0x%08x shd_req 0x%08x\n",
	       addr, latched, req);

	return -ETIMEDOUT;
}

/*
 * Under run_lock and device_lock(). Puts the splash back and frees the buffer
 * only once that has latched; otherwise the buffer stays allocated.
 */
static int flip_restore(void)
{
	void __iomem *decon, *dma;
	int ret = -ENOMEM;

	if (!flip_vaddr)
		return 0;
	if (!simpledrm_bound()) {
		pr_err("flip: simpledrm is not bound, keeping the buffer\n");
		return -ENODEV;
	}
	decon = ioremap(DECON0_BASE, DECON0_SIZE);
	dma = ioremap(DMA1, 0x1000);
	if (decon && dma)
		ret = flip_to(decon, dma, SPLASH_BASE);
	if (dma)
		iounmap(dma);
	if (decon)
		iounmap(decon);
	if (ret) {
		pr_err("flip: splash not confirmed, keeping the buffer\n");
		return ret;
	}
	dma_free_wc(&dma_pdev->dev, PANEL_BYTES, flip_vaddr, flip_dma);
	flip_vaddr = NULL;

	return 0;
}

static void flip_restore_work(struct work_struct *work)
{
	size_t len;
	int ret;

	mutex_lock(&run_lock);
	device_lock(&fbdev_pdev->dev);
	ret = flip_restore();
	device_unlock(&fbdev_pdev->dev);
	len = strlen(flip_result);
	scnprintf(flip_result + len, sizeof(flip_result) - len,
		  "restore %d%s\n", ret,
		  ret ? " (buffer kept)" : ": splash latched, buffer freed");
	mutex_unlock(&run_lock);
}

/* Reads only: the format we fill for, and no flip still pending. */
static int flip_check(void)
{
	u32 ctrl, req, latched;
	int ret;

	ret = reg_read_locked("flip_in_ctrl_0", DMA1 + 0x08, &ctrl);
	if (!ret)
		ret = reg_read_locked("flip_shd_req", DECON0_SHD_REQ, &req);
	if (!ret)
		ret = reg_read_locked("flip_latched_base",
				      DMA1 + DMA_LATCHED + 0x40, &latched);
	if (ret)
		return ret;
	ctrl = (ctrl >> 8) & 0x3f;
	if (ctrl != 0 && ctrl != 4) {
		pr_err("flip: format %u is not ARGB8888 or XRGB8888\n", ctrl);
		return -EPERM;
	}
	/* the gate has already seen the splash in the current base */
	if ((req & SHD_REQ_WIN2) || latched != SPLASH_BASE) {
		pr_err("flip: a flip is pending\n");
		return -EBUSY;
	}

	return 0;
}

/* Under run_lock. Allocates and fills before any register write. */
static int flip_alloc(void)
{
	phys_addr_t phys;
	void *vaddr;
	int ret = -EIO;

	vaddr = dma_alloc_wc(&dma_pdev->dev, PANEL_BYTES, &flip_dma,
			     GFP_KERNEL | __GFP_NOWARN);
	if (!vaddr) {
		pr_err("flip: no %u bytes (%u pages) of contiguous CMA\n",
		       PANEL_BYTES, PANEL_BYTES >> PAGE_SHIFT);
		return -ENOMEM;
	}
	phys = is_vmalloc_addr(vaddr) ?
	       page_to_phys(vmalloc_to_page(vaddr)) : virt_to_phys(vaddr);
	if (phys == flip_dma)
		ret = flip_fill(vaddr);
	else
		pr_err("flip: DMA address %pad is not physical %pa\n",
		       &flip_dma, &phys);
	if (ret) {
		dma_free_wc(&dma_pdev->dev, PANEL_BYTES, vaddr, flip_dma);
		return ret;
	}
	flip_vaddr = vaddr;

	return 0;
}

/* Under run_lock and device_lock(). */
static int flip_start(void)
{
	void __iomem *decon, *dma;
	const char *name;
	u32 v;
	int ret;

	/* a buffer left over from a restore that did not latch */
	ret = flip_restore();
	if (ret)
		return ret;
	ret = gate_check(&name, &v);
	if (!ret)
		ret = te_check();
	if (!ret)
		ret = flip_check();
	if (ret)
		return ret;

	decon = ioremap(DECON0_BASE, DECON0_SIZE);
	dma = ioremap(DMA1, 0x1000);
	if (!decon || !dma)
		ret = -ENOMEM;
	else
		ret = flip_alloc();
	if (!ret) {
		pr_info("flip: showing %pad\n", &flip_dma);
		ret = flip_to(decon, dma, flip_dma);
		if (ret)
			flip_restore();
	}
	if (dma)
		iounmap(dma);
	if (decon)
		iounmap(decon);

	return ret;
}

static ssize_t flip_write(struct file *file, const char __user *ubuf,
			  size_t len, loff_t *ppos)
{
	unsigned int secs;
	int ret;

	ret = run_seconds(ubuf, len, &secs);
	if (ret)
		return ret;

	mutex_lock(&run_lock);
	if (delayed_work_pending(&flip_work)) {
		mutex_unlock(&run_lock);
		return -EBUSY;
	}
	device_lock(&fbdev_pdev->dev);
	ret = flip_start();
	device_unlock(&fbdev_pdev->dev);
	if (ret) {
		scnprintf(flip_result, sizeof(flip_result), "failed: %d%s\n",
			  ret, flip_vaddr ? " (buffer kept)" : "");
	} else {
		scnprintf(flip_result, sizeof(flip_result),
			  "shown %pad for %u s\n", &flip_dma, secs);
		schedule_delayed_work(&flip_work, secs * HZ);
	}
	mutex_unlock(&run_lock);

	return ret ? ret : len;
}

static int flip_show(struct seq_file *s, void *unused)
{
	mutex_lock(&run_lock);
	seq_puts(s, flip_result);
	mutex_unlock(&run_lock);

	return 0;
}

static int flip_open(struct inode *inode, struct file *file)
{
	return single_open(file, flip_show, NULL);
}

static const struct file_operations flip_fops = {
	.owner = THIS_MODULE,
	.open = flip_open,
	.read = seq_read,
	.write = flip_write,
	.llseek = seq_lseek,
	.release = single_release,
};

static int __init probe_init(void)
{
	struct device_node *np;
	unsigned int i;
	int ret;

	if (!of_machine_is_compatible("samsung,p3s"))
		return -ENODEV;

	np = of_find_node_by_path("/chosen/framebuffer");
	if (!np)
		return -ENODEV;
	fbdev_pdev = of_find_device_by_node(np);
	of_node_put(np);
	if (!fbdev_pdev)
		return -ENODEV;

	/* only for the flip buffer: the default CMA area, below 4 GiB */
	dma_pdev = platform_device_register_simple("p3s-panel-probe",
						   PLATFORM_DEVID_NONE,
						   NULL, 0);
	if (IS_ERR(dma_pdev)) {
		ret = PTR_ERR(dma_pdev);
		goto err_put;
	}
	ret = dma_coerce_mask_and_coherent(&dma_pdev->dev, DMA_BIT_MASK(32));
	if (ret)
		goto err_unregister;

	dir = debugfs_create_dir("p3s_panel", NULL);
	for (i = 0; i < ARRAY_SIZE(peeks); i++)
		debugfs_create_file(peeks[i].name, 0400, dir,
				    (void *)&peeks[i], &reg_fops);
	debugfs_create_file("te_rate", 0400, dir, NULL, &te_rate_fops);
	debugfs_create_file("gate", 0400, dir, NULL, &gate_fops);
	debugfs_create_file("irq", 0600, dir, NULL, &irq_fops);
	debugfs_create_file("flip", 0600, dir, NULL, &flip_fops);

	return 0;

err_unregister:
	platform_device_unregister(dma_pdev);
err_put:
	platform_device_put(fbdev_pdev);
	return ret;
}
module_init(probe_init);

static void __exit probe_exit(void)
{
	debugfs_remove_recursive(dir);
	cancel_delayed_work_sync(&flip_work);
	mutex_lock(&run_lock);
	device_lock(&fbdev_pdev->dev);
	flip_restore();
	device_unlock(&fbdev_pdev->dev);
	mutex_unlock(&run_lock);
	/* a kept buffer is leaked on purpose, and its device with it */
	if (flip_vaddr)
		pr_err("flip: leaking %u bytes at %pad until reboot\n",
		       PANEL_BYTES, &flip_dma);
	else
		platform_device_unregister(dma_pdev);
	platform_device_put(fbdev_pdev);
}
module_exit(probe_exit);

MODULE_DESCRIPTION("Exynos 2100 panel pipe probe");
MODULE_LICENSE("GPL");
