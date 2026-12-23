+++ b/drivers/gpu/drm/exynos2100/exynos2100_scanout.c
@@ -0,0 +1,1177 @@
+// SPDX-License-Identifier: GPL-2.0
+/*
+ * Exynos2100 scanout-only DRM driver (DECON0 window 2 <- DPP DMA1).
+ *
+ * Measured on hardware:
+ *  - DMA row pitch = SRC_SIZE.width * 4 (no stride register in use);
+ *    IMG_SIZE stays 1080x2400 and crops padding columns.
+ *  - DECON0 free-runs at ~60 Hz. SPI 250 = frame-start, SPI 249 = frame-done,
+ *    both read INT_PEND (0x70), write-1-to-clear.
+ *  - Address+size latch through SHD_REG_UP_REQ WIN(2); the latched copy is
+ *    readable at DMA + 0x400.
+ */
+#include <linux/delay.h>
+#include <linux/interrupt.h>
+#include <linux/io.h>
+#include <linux/ktime.h>
+#include <linux/hrtimer.h>
+#include <linux/module.h>
+#include <linux/of.h>
+#include <linux/of_reserved_mem.h>
+#include <linux/platform_device.h>
+#include <linux/spinlock.h>
+#include <linux/workqueue.h>
+
+#include <drm/drm_atomic_helper.h>
+#include <drm/drm_connector.h>
+#include <drm/drm_edid.h>
+#include <drm/drm_atomic.h>
+#include <drm/drm_plane.h>
+#include <drm/drm_sysfs.h>
+#include <drm/drm_drv.h>
+#include <drm/drm_fb_dma_helper.h>
+#include <drm/drm_fourcc.h>
+
+/* t2s-dp external connector glue (weak: DP driver may be absent) */
+extern bool t2s_dp_ext_connected(void) __attribute__((weak));
+extern int t2s_dp_ext_edid(u8 *buf) __attribute__((weak));
+extern int t2s_dp_ext_modeset(phys_addr_t fb, u32 pitch, u32 height) __attribute__((weak));
+extern void t2s_dp_ext_set_fb(phys_addr_t fb, u32 pitch, u32 height) __attribute__((weak));
+extern void t2s_dp_ext_blank(void) __attribute__((weak));
+#include <drm/drm_framebuffer.h>
+#include <drm/drm_gem_atomic_helper.h>
+#include <drm/drm_gem_dma_helper.h>
+#include <drm/drm_gem_framebuffer_helper.h>
+#include <drm/drm_managed.h>
+#include <drm/drm_modes.h>
+#include <drm/drm_print.h>
+#include <drm/drm_probe_helper.h>
+#include <drm/drm_simple_kms_helper.h>
+#include <drm/drm_vblank.h>
+
+#define W			1080
+#define H			2400
+#define DMA_SRC_SIZE		0x10	/* [31:16] frame height, [15:0] frame width px */
+#define DMA_BASEADDR_Y8		0x40
+#define DMA_SHD_OFFSET		0x400
+#define SHD_REG_UP_REQ		0x50
+#define SCANOUT_WIN		2
+#define DECON_INT_PEND		0x70
+#define INT_PEND_FRAME_START	BIT(12)
+#define INT_PEND_FRAME_DONE	BIT(13)
+#define LATCH_TIMEOUT_FRAMES	4
+#define FLIP_LOG_MAX		40
+
+/* DSIM command registers (same window the backlight driver uses for
+ * WRDISBV; the two drivers' writes can theoretically interleave, but a
+ * refresh switch is a rare, user-initiated event - noted risk, both
+ * sides use bounded FIFO waits). */
+#define DSIM_FIFOCTRL		0x0068
+#define DSIM_PKTHDR		0x0058
+#define DSIM_PAYLOAD		0x005c
+#define DSIM_CMD_CONFIG		0x0080
+#define DSIM_FIFOCTRL_EMPTY_PL	BIT(8)
+#define DSIM_FIFOCTRL_EMPTY_PH	BIT(10)
+#define DSIM_CMD_CONFIG_PKT_GO_EN	BIT(16)
+#define DSIM_PKTHDR_ID(x)	((x) << 0)
+#define DSIM_PKTHDR_DATA0(x)	((x) << 8)
+#define DSIM_PKTHDR_DATA1(x)	((x) << 16)
+#define MIPI_DSI_DCS_SHORT_WRITE		0x05
+#define MIPI_DSI_DCS_SHORT_WRITE_PARAM	0x15
+#define MIPI_DSI_DCS_LONG_WRITE		0x39
+#define MIPI_DSI_DSC_PRA		0x07	/* vendor dsim.h enum */
+#define MIPI_DSI_DSC_PPS		0x0a
+
+struct x2100 {
+	struct drm_device drm;
+	struct drm_simple_display_pipe pipe;
+	struct drm_connector conn;
+	struct drm_crtc crtc2;
+	struct drm_plane plane2;
+	struct drm_encoder enc2;
+	struct drm_connector conn2;
+	atomic64_t dp_vbl_count;
+	bool dp_vbl_ref;
+	bool dp_trained;
+	struct delayed_work dp_modeset_work;
+	struct hrtimer dp_vbl_timer;
+	dma_addr_t dp_fb_phys;
+	u32 dp_fb_pitch;
+	u32 dp_fb_height;
+	void __iomem *decon, *dma;
+	void __iomem *dsim;		/* optional: refresh switching */
+	int cur_refresh;		/* panel rate currently driven (assumed 60 at boot) */
+	int want_refresh;
+	struct work_struct refresh_work;
+	u32 boot_base, boot_size;
+	void __iomem *boot_map;		/* ioremap of boot fb, for blanking */
+	size_t boot_bytes;
+	bool panel_blanked;		/* DISPOFF sent, not yet DISPON'd */
+	/* pending flip, protected by drm.event_lock */
+	bool pend, pend_vbl;
+	u32 pend_addr, pend_size;
+	unsigned int pend_frames, nlog;
+	struct drm_pending_vblank_event *pend_ev;
+	/* queued flip, applied when pend completes (event_lock held) */
+	bool pend_next;
+	struct drm_framebuffer *pend_next_fb;
+	struct drm_pending_vblank_event *pend_next_ev;
+	u32 pend_next_addr, pend_next_size;
+	ktime_t t_issue;
+};
+
+/* event_lock held */
+static void x2100_finish(struct x2100 *x, const char *why)
+{
+	struct drm_crtc *crtc = &x->pipe.crtc;
+
+	lockdep_assert_held(&x->drm.event_lock);
+	if (x->pend_ev)
+		drm_crtc_send_vblank_event(crtc, x->pend_ev);
+	if (x->pend_vbl)
+		drm_crtc_vblank_put(crtc);
+	if (x->nlog < FLIP_LOG_MAX) {
+		x->nlog++;
+		dev_info(x->drm.dev, "flip %08x/%08x done at %s after %lld us\n",
+			 x->pend_addr, x->pend_size, why,
+			 (long long)ktime_us_delta(ktime_get(), x->t_issue));
+	}
+	x->pend_vbl = false;
+	x->pend_ev = NULL;
+	if (x->pend_next) {
+		x->pend_next = false;
+		x->pend_addr = x->pend_next_addr;
+		x->pend_size = x->pend_next_size;
+		writel(x->pend_addr, x->dma + DMA_BASEADDR_Y8);
+		writel(x->pend_size, x->dma + DMA_SRC_SIZE);
+		writel(BIT(SCANOUT_WIN), x->decon + SHD_REG_UP_REQ);
+		drm_framebuffer_put(x->pend_next_fb);
+		x->pend_next_fb = NULL;
+		x->pend_ev = x->pend_next_ev;
+		x->pend_next_ev = NULL;
+		x->pend_frames = 0;
+		x->t_issue = ktime_get();
+		x->pend_vbl = (drm_crtc_vblank_get(crtc) == 0);
+	} else {
+		x->pend = false;
+	}
+}
+
+static void x2100_check_latch(struct x2100 *x, bool done)
+{
+	unsigned long flags;
+
+	spin_lock_irqsave(&x->drm.event_lock, flags);
+	if (x->pend) {
+		u32 a = readl(x->dma + DMA_BASEADDR_Y8 + DMA_SHD_OFFSET);
+		u32 s = readl(x->dma + DMA_SRC_SIZE + DMA_SHD_OFFSET);
+
+		if (done)
+			x->pend_frames++;
+		if (a == x->pend_addr && s == x->pend_size)
+			x2100_finish(x, done ? "frame-done" : "frame-start");
+		else if (x->pend_frames >= LATCH_TIMEOUT_FRAMES)
+			x2100_finish(x, "TIMEOUT (latch not seen)");
+	}
+	spin_unlock_irqrestore(&x->drm.event_lock, flags);
+}
+
+static irqreturn_t x2100_irq_fs(int irq, void *data)
+{
+	struct x2100 *x = data;
+
+	if (!(readl(x->decon + DECON_INT_PEND) & INT_PEND_FRAME_START))
+		return IRQ_NONE;
+	writel(INT_PEND_FRAME_START, x->decon + DECON_INT_PEND);
+	drm_crtc_handle_vblank(&x->pipe.crtc);
+	x2100_check_latch(x, false);
+	return IRQ_HANDLED;
+}
+
+static irqreturn_t x2100_irq_fd(int irq, void *data)
+{
+	struct x2100 *x = data;
+
+	if (!(readl(x->decon + DECON_INT_PEND) & INT_PEND_FRAME_DONE))
+		return IRQ_NONE;
+	writel(INT_PEND_FRAME_DONE, x->decon + DECON_INT_PEND);
+	x2100_check_latch(x, true);
+	return IRQ_HANDLED;
+}
+
+static int x2100_dsim_wait_empty(void __iomem *regs)
+{
+	int i;
+
+	for (i = 0; i < 5000; i++) {
+		u32 v = readl(regs + DSIM_FIFOCTRL);
+
+		if ((v & DSIM_FIFOCTRL_EMPTY_PH) && (v & DSIM_FIFOCTRL_EMPTY_PL))
+			return 0;
+		usleep_range(10, 20);
+	}
+	return -ETIMEDOUT;
+}
+
+/* DCS long write of len bytes (vendor dsim_write_data order). */
+static int x2100_dsim_long(void __iomem *regs, const u8 *data, int len)
+{
+	u32 cfg, payload = 0;
+	int ret, i;
+
+	if (len < 1 || len > 4)
+		return -EINVAL;
+	ret = x2100_dsim_wait_empty(regs);
+	if (ret)
+		return ret;
+	for (i = 0; i < len; i++)
+		payload |= (u32)data[i] << (8 * i);
+	cfg = readl(regs + DSIM_CMD_CONFIG);
+	writel(cfg | DSIM_CMD_CONFIG_PKT_GO_EN, regs + DSIM_CMD_CONFIG);
+	writel(payload, regs + DSIM_PAYLOAD);
+	writel(DSIM_PKTHDR_ID(MIPI_DSI_DCS_LONG_WRITE) |
+	       DSIM_PKTHDR_DATA0(len) | DSIM_PKTHDR_DATA1(0),
+	       regs + DSIM_PKTHDR);
+	writel(cfg & ~DSIM_CMD_CONFIG_PKT_GO_EN, regs + DSIM_CMD_CONFIG);
+	return x2100_dsim_wait_empty(regs);
+}
+
+static int x2100_dsim_long3(void __iomem *regs, u8 cmd, u8 p0, u8 p1)
+{
+	u8 d[3] = { cmd, p0, p1 };
+
+	return x2100_dsim_long(regs, d, 3);
+}
+
+/* DCS short write with one parameter [cmd, param]. */
+static int x2100_dsim_short1(void __iomem *regs, u8 cmd, u8 param)
+{
+	u32 cfg;
+	int ret = x2100_dsim_wait_empty(regs);
+
+	if (ret)
+		return ret;
+	cfg = readl(regs + DSIM_CMD_CONFIG);
+	writel(cfg | DSIM_CMD_CONFIG_PKT_GO_EN, regs + DSIM_CMD_CONFIG);
+	writel(DSIM_PKTHDR_ID(MIPI_DSI_DCS_SHORT_WRITE_PARAM) |
+	       DSIM_PKTHDR_DATA0(cmd) | DSIM_PKTHDR_DATA1(param),
+	       regs + DSIM_PKTHDR);
+	writel(cfg & ~DSIM_CMD_CONFIG_PKT_GO_EN, regs + DSIM_CMD_CONFIG);
+	return x2100_dsim_wait_empty(regs);
+}
+
+/* DCS short write with no parameters (DISPOFF/DISPON/SLPIN/SLPOUT). */
+static int x2100_dsim_short0(void __iomem *regs, u8 cmd)
+{
+	u32 cfg;
+	int ret = x2100_dsim_wait_empty(regs);
+
+	if (ret)
+		return ret;
+	cfg = readl(regs + DSIM_CMD_CONFIG);
+	writel(cfg | DSIM_CMD_CONFIG_PKT_GO_EN, regs + DSIM_CMD_CONFIG);
+	writel(DSIM_PKTHDR_ID(MIPI_DSI_DCS_SHORT_WRITE) |
+	       DSIM_PKTHDR_DATA0(cmd), regs + DSIM_PKTHDR);
+	writel(cfg & ~DSIM_CMD_CONFIG_PKT_GO_EN, regs + DSIM_CMD_CONFIG);
+	return x2100_dsim_wait_empty(regs);
+}
+
+/* Short packet with explicit header bytes (DSC_PRA). */
+static int x2100_dsim_short_pkt(void __iomem *regs, u8 id, u8 d0, u8 d1)
+{
+	u32 cfg;
+	int ret = x2100_dsim_wait_empty(regs);
+
+	if (ret)
+		return ret;
+	cfg = readl(regs + DSIM_CMD_CONFIG);
+	writel(cfg | DSIM_CMD_CONFIG_PKT_GO_EN, regs + DSIM_CMD_CONFIG);
+	writel(DSIM_PKTHDR_ID(id) | DSIM_PKTHDR_DATA0(d0) |
+	       DSIM_PKTHDR_DATA1(d1), regs + DSIM_PKTHDR);
+	writel(cfg & ~DSIM_CMD_CONFIG_PKT_GO_EN, regs + DSIM_CMD_CONFIG);
+	return x2100_dsim_wait_empty(regs);
+}
+
+/* Generic long write, vendor dsim_write_data order: packet-go on,
+ * payload words (LE), header (id, len_lo, len_hi), packet-go off. */
+static int x2100_dsim_long_generic(void __iomem *regs, u8 id,
+				   const u8 *data, int len)
+{
+	u32 cfg;
+	int ret, i;
+
+	if (len < 1 || len > 2048)
+		return -EINVAL;
+	ret = x2100_dsim_wait_empty(regs);
+	if (ret)
+		return ret;
+	cfg = readl(regs + DSIM_CMD_CONFIG);
+	writel(cfg | DSIM_CMD_CONFIG_PKT_GO_EN, regs + DSIM_CMD_CONFIG);
+	for (i = 0; i < len; i += 4) {
+		u32 word = 0;
+		int j;
+
+		for (j = 0; j < 4 && i + j < len; j++)
+			word |= (u32)data[i + j] << (8 * j);
+		writel(word, regs + DSIM_PAYLOAD);
+	}
+	writel(DSIM_PKTHDR_ID(id) | DSIM_PKTHDR_DATA0(len & 0xff) |
+	       DSIM_PKTHDR_DATA1((len >> 8) & 0xff), regs + DSIM_PKTHDR);
+	writel(cfg & ~DSIM_CMD_CONFIG_PKT_GO_EN, regs + DSIM_CMD_CONFIG);
+	return x2100_dsim_wait_empty(regs);
+}
+
+/* Vendor SEQ_PPS_SLICE (panel-samsung-s6e3fab.c): DSC PPS for
+ * 1080x2400, slice 540x120. Copied verbatim. */
+static const u8 seq_pps_slice[] = {
+	0x11, 0x00, 0x00, 0x89, 0x30, 0x80, 0x09, 0x60,
+	0x04, 0x38, 0x00, 0x78, 0x02, 0x1C, 0x02, 0x1C,
+	0x02, 0x00, 0x02, 0x0E, 0x00, 0x20, 0x0B, 0xAF,
+	0x00, 0x07, 0x00, 0x0C, 0x00, 0xCF, 0x00, 0xD9,
+	0x18, 0x00, 0x10, 0xF0, 0x03, 0x0C, 0x20, 0x00,
+	0x06, 0x0B, 0x0B, 0x33, 0x0E, 0x1C, 0x2A, 0x38,
+	0x46, 0x54, 0x62, 0x69, 0x70, 0x77, 0x79, 0x7B,
+	0x7D, 0x7E, 0x01, 0x02, 0x01, 0x00, 0x09, 0x40,
+	0x09, 0xBE, 0x19, 0xFC, 0x19, 0xFA, 0x19, 0xF8,
+	0x1A, 0x38, 0x1A, 0x78, 0x1A, 0xB6, 0x2A, 0xF6,
+	0x2B, 0x34, 0x2B, 0x74, 0x3B, 0x74, 0x6B, 0xF4,
+};
+
+/*
+ * Panel blank/unblank, full vendor s6e3fab sequences (suspend/displayon).
+ * v123c: DISPOFF-only toggling (v123/v123b) still flashed white/green
+ * garbage on blank/suspend/poweroff/reboot - the DDIC must be fully
+ * slept and properly re-initialized (DSC/TE/FFC/fps), not just toggled.
+ */
+/* (x2100_panel_off DISPOFF-only helper removed in v123c: disable now
+ * uses the full vendor panel_sleep, enable the full displayon.) */
+
+/* Zero the bootloader framebuffer so DECON can never scan stale/garbage
+ * content while the panel is blank or waking (white/green flash bug:
+ * disable restored this buffer with the panel still lit, and its
+ * contents are by then a partially overwritten old frame). */
+static void x2100_blank_boot_buffer(struct x2100 *x)
+{
+	if (x->boot_map && x->boot_bytes)
+		memset_io(x->boot_map, 0, x->boot_bytes);
+}
+
+/* Full vendor panel suspend (s6e3fab_suspend): unlock, DISPOFF, SLPIN.
+ * Used on pipe disable (blank/suspend) and at shutdown/reboot: leaving
+ * the DDIC asleep lets the next firmware (LK/Android) wake it cleanly
+ * instead of flashing stale GRAM while it reconfigures the link, and
+ * our own enable replays the full vendor displayon. Vendor delays:
+ * 10 ms after DISPOFF, 200 ms after SLPIN. No relock, mirroring vendor
+ * (next fw/displayon unlocks anyway). */
+static void x2100_panel_sleep(struct x2100 *x)
+{
+	int ret = 0;
+
+	if (!x->dsim)
+		return;
+	ret |= x2100_dsim_long3(x->dsim, 0xF0, 0x5A, 0x5A);
+	ret |= x2100_dsim_short0(x->dsim, 0x28);	/* DISPOFF */
+	usleep_range(10000, 11000);
+	ret |= x2100_dsim_short0(x->dsim, 0x10);	/* SLPIN */
+	msleep(200);
+	x->panel_blanked = true;
+	dev_info(x->drm.dev, "panel sleep (shutdown) ret %d\n", ret);
+}
+
+/* Full vendor displayon (s6e3fab_displayon non-AOD branch): DSC PRA+PPS,
+ * SLPOUT + 200 ms, B9 TE timing, BCTRL on, WRDISBV max (backlight driver
+ * re-applies user brightness right after; its dedupe was removed for
+ * this), TE on, ESD flag, B9 wake, FFC, fps per tracked rate, F7, DISPON.
+ * Runs only when waking from our own panel_sleep (panel_blanked). */
+static void x2100_panel_on(struct x2100 *x)
+{
+	int ret = 0;
+
+	dev_info(x->drm.dev, "panel_on enter blanked=%d\n", x->panel_blanked);
+	u8 b9_sleep[] = { 0xB9, 0x00, 0xC0, 0x8C, 0x09, 0x00, 0x00, 0x00, 0x11, 0x03 };
+	u8 b9_wake[] = { 0xB9, 0x00, 0xC0, 0x8C, 0x09 };
+	u8 ed_seq[] = { 0xED, 0x04, 0x44 };
+	u8 ffc_seq[] = { 0xC5, 0x09, 0x10, 0x68, 0x22, 0x02, 0x22, 0x02 };
+	u8 dbv_max[] = { 0x51, 0xff, 0x7f };
+
+	if (!x->dsim)
+		return;
+	ret |= x2100_dsim_long3(x->dsim, 0xF0, 0x5A, 0x5A);
+	ret |= x2100_dsim_long3(x->dsim, 0xFC, 0x5A, 0x5A);
+	ret |= x2100_dsim_short_pkt(x->dsim, MIPI_DSI_DSC_PRA, 0x01, 0x00);
+	ret |= x2100_dsim_long_generic(x->dsim, MIPI_DSI_DSC_PPS,
+				       seq_pps_slice, ARRAY_SIZE(seq_pps_slice));
+	ret |= x2100_dsim_short0(x->dsim, 0x11);	/* SLPOUT */
+	msleep(200);
+	ret |= x2100_dsim_long_generic(x->dsim, MIPI_DSI_DCS_LONG_WRITE,
+				       b9_sleep, sizeof(b9_sleep));
+	ret |= x2100_dsim_short1(x->dsim, 0x53, 0x20);	/* BCTRL on */
+	ret |= x2100_dsim_long(x->dsim, dbv_max, sizeof(dbv_max));
+	ret |= x2100_dsim_short0(x->dsim, 0x35);	/* TE on */
+	ret |= x2100_dsim_long(x->dsim, ed_seq, sizeof(ed_seq));
+	ret |= x2100_dsim_long_generic(x->dsim, MIPI_DSI_DCS_LONG_WRITE,
+				       b9_wake, sizeof(b9_wake));
+	ret |= x2100_dsim_long_generic(x->dsim, MIPI_DSI_DCS_LONG_WRITE,
+				       ffc_seq, sizeof(ffc_seq));
+	ret |= x2100_dsim_short1(x->dsim, 0x60,
+				 x->cur_refresh == 120 ? 0x20 : 0x00);
+	ret |= x2100_dsim_short1(x->dsim, 0xF7, 0x0F);
+	ret |= x2100_dsim_short0(x->dsim, 0x29);	/* DISPON */
+	ret |= x2100_dsim_long3(x->dsim, 0xF0, 0xA5, 0xA5);
+	x->cur_refresh = x->want_refresh;
+	x->panel_blanked = false;
+	dev_info(x->drm.dev, "panel displayon (full) ret %d\n", ret);
+}
+
+/*
+ * Vendor s6e3fab fps switch, v97-proven minimal form: F0 unlock,
+ * 0x60 fps (0x00=60, 0x20=120), F7 panel update, F0 lock. The AOR/VFP
+ * writes from the abandoned v98 48 Hz experiment are gone for good:
+ * they were reachable via invalid-mode bucketing at blank/shutdown
+ * and corrupted the DDIC (white/green flash bug, root-caused via
+ * journal 2026-12-07). Gamma/osc/ltps packets are fps-independent
+ * within HS mode (LK already programmed them) and not replayed.
+ */
+static void x2100_refresh_work(struct work_struct *w)
+{
+	struct x2100 *x = container_of(w, struct x2100, refresh_work);
+	int hz = x->want_refresh;
+	int ret = 0;
+
+	/* Never touch a sleeping panel (work queued before blank must
+	 * not fire after panel_sleep; displayon reapplies fps from
+	 * cur_refresh, and the next modeset re-queues if still needed).
+	 * 48 Hz path removed entirely: it was reachable via the old
+	 * bucketing of invalid/0 Hz modes at blank/shutdown and wrote
+	 * the corrupting AOR/VFP config (see x2100_queue_refresh). */
+	if (!x->dsim || hz == x->cur_refresh)
+		return;
+	if (hz != 60 && hz != 120)
+		return;
+	ret |= x2100_dsim_long3(x->dsim, 0xF0, 0x5A, 0x5A);
+	ret |= x2100_dsim_short1(x->dsim, 0x60, hz == 120 ? 0x20 : 0x00);
+	ret |= x2100_dsim_short1(x->dsim, 0xF7, 0x0F);
+	ret |= x2100_dsim_long3(x->dsim, 0xF0, 0xA5, 0xA5);
+	if (!ret)
+		x->cur_refresh = hz;
+	dev_info(x->drm.dev, "panel refresh -> %d Hz (want %d) ret %d\n",
+		 x->cur_refresh, hz, ret);
+}
+
+static void x2100_queue_refresh(struct x2100 *x, int hz)
+{
+	/* ROOT CAUSE of the white/green flash bug (found via journal
+	 * 2026-12-07): during blank/shutdown commits the CRTC mode is
+	 * zeroed, vrefresh=0 bucketed to 48 here, and the refresh work
+	 * then wrote the v98 48 Hz AOR/VFP config to the panel (even
+	 * after panel_sleep at shutdown -> "panel refresh -> 48 Hz"
+	 * right after "panel sleep ret 0" in the log). 48 Hz is not
+	 * advertised and must never be queued: ignore invalid rates
+	 * and bucket everything else to 60/120 only. */
+	if (hz < 50 || hz > 1000)
+		return;
+	hz = hz > 90 ? 120 : 60;	/* bucket CVT-rounded values */
+	if (hz == x->cur_refresh || hz == x->want_refresh)
+		return;
+	x->want_refresh = hz;
+	schedule_work(&x->refresh_work);
+}
+
+static int x2100_enable_vblank(struct drm_simple_display_pipe *p)
+{
+	return 0;	/* frame-start IRQ runs continuously */
+}
+
+static void x2100_disable_vblank(struct drm_simple_display_pipe *p)
+{
+}
+
+/* event_lock held. Programs address + size, then requests the window update. */
+static void x2100_flip(struct x2100 *x, struct drm_plane_state *ps)
+{
+	dma_addr_t addr = drm_fb_dma_get_gem_addr(ps->fb, ps, 0);
+	u32 pitch = ps->fb->pitches[0];
+
+	x->pend_addr = lower_32_bits(addr);
+	x->pend_size = (H << 16) | (pitch / 4);
+	writel(x->pend_addr, x->dma + DMA_BASEADDR_Y8);
+	writel(x->pend_size, x->dma + DMA_SRC_SIZE);
+	writel(BIT(SCANOUT_WIN), x->decon + SHD_REG_UP_REQ);
+}
+
+static int x2100_check(struct drm_simple_display_pipe *p,
+		       struct drm_plane_state *ps,
+		       struct drm_crtc_state *cs)
+{
+	struct x2100 *x = container_of(p, struct x2100, pipe);
+	struct drm_framebuffer *fb = ps->fb;
+	dma_addr_t addr;
+
+	u32 pitch;
+
+	if (!fb)
+		return 0;
+	pitch = fb->pitches[0];
+	if (fb->format->format != DRM_FORMAT_XRGB8888 || (pitch & 3) ||
+	    pitch / 4 < W || pitch / 4 > 0xffff || fb->height < H) {
+		drm_dbg_kms(&x->drm, "unsupported fb %ux%u pitch %u\n",
+			    fb->width, fb->height, pitch);
+		return -EINVAL;
+	}
+	addr = drm_fb_dma_get_gem_addr(fb, ps, 0);
+	if ((u64)addr >> 32 || ((u64)addr + (u64)pitch * H) >> 32) {
+		drm_dbg_kms(&x->drm, "fb above 4 GiB\n");
+		return -EINVAL;
+	}
+	return 0;
+}
+
+static void x2100_update(struct drm_simple_display_pipe *p,
+			 struct drm_plane_state *old)
+{
+	struct x2100 *x = container_of(p, struct x2100, pipe);
+	struct drm_crtc *crtc = &p->crtc;
+	struct drm_pending_vblank_event *ev = crtc->state->event;
+	unsigned long flags;
+
+	crtc->state->event = NULL;
+	x2100_queue_refresh(x, drm_mode_vrefresh(&crtc->state->mode));
+	spin_lock_irqsave(&x->drm.event_lock, flags);
+	if (!p->plane.state->fb) {
+		if (ev)
+			drm_crtc_send_vblank_event(crtc, ev);
+		spin_unlock_irqrestore(&x->drm.event_lock, flags);
+		return;
+	}
+	if (x->pend) {
+		/* Queue this flip for apply-at-completion instead of
+		 * superseding: firing the pending event early told
+		 * mutter a buffer was displayed that never was, breaking
+		 * buffer-age damage tracking (black strobing when a
+		 * frequently-repainting window forces recomposites). */
+		if (x->pend_next) {
+			drm_crtc_send_vblank_event(crtc, x->pend_next_ev);
+			drm_framebuffer_put(x->pend_next_fb);
+			x->pend_next_ev = NULL;
+			x->pend_next_fb = NULL;
+		}
+		x->pend_next = true;
+		drm_framebuffer_get(p->plane.state->fb);
+		x->pend_next_fb = p->plane.state->fb;
+		x->pend_next_ev = ev;
+		x->pend_next_addr = lower_32_bits(drm_fb_dma_get_gem_addr(p->plane.state->fb, p->plane.state, 0));
+		x->pend_next_size = (H << 16) | (p->plane.state->fb->pitches[0] / 4);
+		spin_unlock_irqrestore(&x->drm.event_lock, flags);
+		return;
+	}
+	x2100_flip(x, p->plane.state);
+	x->pend = true;
+	x->pend_ev = ev;
+	x->pend_frames = 0;
+	x->t_issue = ktime_get();
+	x->pend_vbl = (drm_crtc_vblank_get(crtc) == 0);
+	spin_unlock_irqrestore(&x->drm.event_lock, flags);
+}
+
+static void x2100_enable(struct drm_simple_display_pipe *p,
+			 struct drm_crtc_state *cs, struct drm_plane_state *ps)
+{
+	struct x2100 *x = container_of(p, struct x2100, pipe);
+
+	drm_crtc_vblank_on(&p->crtc);
+	x2100_queue_refresh(x, drm_mode_vrefresh(&cs->mode));
+	if (ps->fb)
+		dev_dbg(x->drm.dev, "enable: fb %ux%u pitch %u\n",
+			ps->fb->width, ps->fb->height, ps->fb->pitches[0]);
+}
+
+static void x2100_disable(struct drm_simple_display_pipe *p)
+{
+	struct x2100 *x = container_of(p, struct x2100, pipe);
+	unsigned long flags;
+
+	spin_lock_irqsave(&x->drm.event_lock, flags);
+	if (x->pend_next) {
+		if (x->pend_next_ev)
+			drm_crtc_send_vblank_event(&x->pipe.crtc, x->pend_next_ev);
+		drm_framebuffer_put(x->pend_next_fb);
+		x->pend_next_ev = NULL;
+		x->pend_next_fb = NULL;
+		x->pend_next = false;
+	}
+	if (x->pend)
+		x2100_finish(x, "disable");
+	spin_unlock_irqrestore(&x->drm.event_lock, flags);
+	drm_crtc_vblank_off(&p->crtc);
+	/* Hand scanout back to the bootloader buffer and geometry (simpledrm). */
+	writel(x->boot_base, x->dma + DMA_BASEADDR_Y8);
+	writel(x->boot_size, x->dma + DMA_SRC_SIZE);
+	writel(BIT(SCANOUT_WIN), x->decon + SHD_REG_UP_REQ);
+}
+
+static const struct drm_simple_display_pipe_funcs x2100_pipe_funcs = {
+	.check = x2100_check,
+	.enable = x2100_enable,
+	.disable = x2100_disable,
+	.update = x2100_update,
+	.enable_vblank = x2100_enable_vblank,
+	.disable_vblank = x2100_disable_vblank,
+};
+
+static int x2100_get_modes(struct drm_connector *c)
+{
+	struct drm_display_mode *m, *m120;
+	int count = 0;
+
+	m = drm_cvt_mode(c->dev, W, H, 60, false, false, false);
+	if (!m)
+		return 0;
+	m->type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED;
+	drm_mode_probed_add(c, m);
+	count++;
+
+	/* Same timings at 2x clock; hardware ignores the mode clock (panel
+	 * TE rate is switched via DCS in x2100_refresh_work). This is what
+	 * makes GNOME/Settings offer a refresh-rate choice. */
+	m120 = drm_mode_duplicate(c->dev, m);
+	if (m120) {
+
+		m120->type = DRM_MODE_TYPE_DRIVER;
+		m120->clock *= 2;	/* drm_mode_vrefresh() now computes ~120 */
+		drm_mode_probed_add(c, m120);
+		count++;
+
+		/* 48 Hz mode removed (v99): switching to it faded the panel
+		 * white->green->black until reboot. LK's DECON timing is
+		 * programmed for its boot rate; 48 Hz needs DECON porch
+		 * changes too (vendor reprograms DECON per fps), which we
+		 * don't do. (Refresh work's 48 path was later removed
+		 * entirely - it was reachable via invalid-mode bucketing
+		 * at blank/shutdown; see x2100_queue_refresh.) */
+	}
+	return count;
+}
+
+static const struct drm_connector_helper_funcs x2100_conn_helper = {
+	.get_modes = x2100_get_modes,
+};
+
+static const struct drm_connector_funcs x2100_conn_funcs = {
+	.reset = drm_atomic_helper_connector_reset,
+	.fill_modes = drm_helper_probe_single_connector_modes,
+	.destroy = drm_connector_cleanup,
+	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state,
+	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state,
+};
+
+static const struct drm_mode_config_funcs x2100_mode_funcs = {
+	.fb_create = drm_gem_fb_create,
+	.atomic_check = drm_atomic_helper_check,
+	.atomic_commit = drm_atomic_helper_commit,
+};
+
+DEFINE_DRM_GEM_DMA_FOPS(x2100_fops);
+
+/*
+ * The DMA pitch is SRC_SIZE.width * 4 and x2100_flip() programs it from the
+ * framebuffer, so any pitch that is a multiple of 4 works. Default: pad dumb
+ * buffers to 64 px (pitch 4352, 64-byte aligned for Mali).
+ */
+static bool pad_pitch = true;
+module_param(pad_pitch, bool, 0444);
+MODULE_PARM_DESC(pad_pitch, "Pad dumb buffer width to 64 px");
+
+static int x2100_dumb_create(struct drm_file *f, struct drm_device *d,
+			     struct drm_mode_create_dumb *args)
+{
+	if (pad_pitch)
+		args->width = ALIGN(args->width, 64);
+	return drm_gem_dma_dumb_create(f, d, args);
+}
+
+static const struct drm_driver x2100_driver = {
+	.driver_features = DRIVER_GEM | DRIVER_MODESET | DRIVER_ATOMIC,
+	.fops = &x2100_fops,
+	DRM_GEM_DMA_DRIVER_OPS,
+	.dumb_create = x2100_dumb_create,
+	.name = "exynos2100-scanout",
+	.desc = "Exynos2100 scanout-only",
+	.major = 0,
+	.minor = 2,
+};
+
+static const u32 x2100_formats[] = { DRM_FORMAT_XRGB8888 };
+
+
+/* --- external DP connector: second pipe on DECON2/DPP2 (t2s-dp) --- */
+static struct x2100 *x2100_inst;
+
+void x2100_dp_hotplug(void)
+{
+	if (x2100_inst)
+		drm_sysfs_hotplug_event(&x2100_inst->drm);
+}
+EXPORT_SYMBOL_GPL(x2100_dp_hotplug);
+
+static bool x2100_dp_ready(void)
+{
+	return t2s_dp_ext_connected && t2s_dp_ext_connected();
+}
+
+static void x2100_dp_modeset_work(struct work_struct *w)
+{
+	struct x2100 *x = container_of(w, struct x2100, dp_modeset_work.work);
+	int ret = -ENODEV;
+
+	if (t2s_dp_ext_modeset)
+		ret = t2s_dp_ext_modeset(x->dp_fb_phys, x->dp_fb_pitch,
+					 x->dp_fb_height);
+	if (!ret)
+		x->dp_trained = true;
+	dev_info(x->drm.dev, "DP ext modeset(work) ret %d fb %pad\n",
+		 ret, &x->dp_fb_phys);
+}
+
+static u32 x2100_dp_get_vblank_counter(struct drm_crtc *crtc)
+{
+	struct x2100 *x = container_of(crtc, struct x2100, crtc2);
+
+	return (u32)atomic64_read(&x->dp_vbl_count);
+}
+
+static enum hrtimer_restart x2100_dp_vbl_timer(struct hrtimer *t)
+{
+	struct x2100 *x = container_of(t, struct x2100, dp_vbl_timer);
+
+	atomic64_inc(&x->dp_vbl_count);
+	drm_crtc_handle_vblank(&x->crtc2);
+	hrtimer_forward_now(t, ms_to_ktime(16));
+	return HRTIMER_RESTART;
+}
+
+static int x2100_dp_enable_vblank(struct drm_crtc *crtc)
+{
+	struct x2100 *x = container_of(crtc, struct x2100, crtc2);
+
+	hrtimer_start(&x->dp_vbl_timer, ms_to_ktime(16),
+		      HRTIMER_MODE_REL);
+	return 0;
+}
+
+static void x2100_dp_disable_vblank(struct drm_crtc *crtc)
+{
+	struct x2100 *x = container_of(crtc, struct x2100, crtc2);
+
+	hrtimer_cancel(&x->dp_vbl_timer);
+}
+
+static int x2100_dp_crtc_atomic_check(struct drm_crtc *crtc,
+				      struct drm_atomic_commit *state)
+{
+	struct drm_crtc_state *cs = drm_atomic_get_new_crtc_state(state, crtc);
+
+	if (cs->enable) {
+		const struct drm_display_mode *m = &cs->mode;
+
+		if (m->hdisplay != 1920 || m->vdisplay != 1080 ||
+		    m->clock < 100000 || m->clock > 200000)
+			return -EINVAL;
+	}
+	return 0;
+}
+
+static void x2100_dp_crtc_atomic_enable(struct drm_crtc *crtc,
+					struct drm_atomic_commit *state)
+{
+	struct x2100 *x = container_of(crtc, struct x2100, crtc2);
+	struct drm_plane_state *ps = crtc->primary->state;
+
+	drm_crtc_vblank_on(crtc);
+	/* Hold a vblank ref while enabled: with offdelay>0 the core
+	 * only calls enable_vblank when refcount>0 at vblank_on,
+	 * otherwise our hrtimer never restarts after a disable
+	 * cycle and flip events stall forever. */
+	drm_crtc_vblank_get(crtc);
+	if (ps && ps->fb) {
+		x->dp_fb_phys = drm_fb_dma_get_gem_addr(ps->fb, ps, 0);
+		x->dp_fb_pitch = ps->fb->pitches[0];
+		x->dp_fb_height = ps->fb->height;
+		x->dp_trained = false;
+		/* Delay past MUIC VDM settling (workqueue context). */
+		schedule_delayed_work(&x->dp_modeset_work,
+				      msecs_to_jiffies(3000));
+	}
+	dev_info(x->drm.dev, "DP ext enable scheduled\n");
+}
+
+static void x2100_dp_crtc_atomic_disable(struct drm_crtc *crtc,
+					 struct drm_atomic_commit *state)
+{
+	struct x2100 *x = container_of(crtc, struct x2100, crtc2);
+
+	cancel_delayed_work_sync(&x->dp_modeset_work);
+	if (x->dp_trained && t2s_dp_ext_blank)
+		t2s_dp_ext_blank();
+	x->dp_trained = false;
+	drm_crtc_vblank_put(crtc);
+	drm_crtc_vblank_off(crtc);
+	dev_info(x->drm.dev, "DP ext disable\n");
+}
+
+static void x2100_dp_crtc_atomic_flush(struct drm_crtc *crtc,
+					 struct drm_atomic_commit *state)
+{
+	struct x2100 *x = container_of(crtc, struct x2100, crtc2);
+	struct drm_crtc_state *cs = drm_atomic_get_new_crtc_state(state, crtc);
+	unsigned long flags;
+
+	if (!cs->event)
+		return;
+	if (!cs->enable || !x->dp_trained) {
+		/* No link/no vblank will ever come: complete the flip
+		 * event now instead of arming it (armed events on an
+		 * untrained/disabled DP CRTC hang the atomic commit
+		 * wait forever - freeze on dock unplug). */
+		spin_lock_irqsave(&crtc->dev->event_lock, flags);
+		drm_crtc_send_vblank_event(crtc, cs->event);
+		spin_unlock_irqrestore(&crtc->dev->event_lock, flags);
+		cs->event = NULL;
+		return;
+	}
+	spin_lock_irqsave(&crtc->dev->event_lock, flags);
+	drm_crtc_arm_vblank_event(crtc, cs->event);
+	spin_unlock_irqrestore(&crtc->dev->event_lock, flags);
+	cs->event = NULL;
+}
+
+static const struct drm_crtc_helper_funcs x2100_dp_crtc_helper = {
+	.atomic_check = x2100_dp_crtc_atomic_check,
+	.atomic_enable = x2100_dp_crtc_atomic_enable,
+	.atomic_disable = x2100_dp_crtc_atomic_disable,
+	.atomic_flush = x2100_dp_crtc_atomic_flush,
+};
+
+static const struct drm_crtc_funcs x2100_dp_crtc_funcs = {
+	.reset = drm_atomic_helper_crtc_reset,
+	.destroy = drm_crtc_cleanup,
+	.set_config = drm_atomic_helper_set_config,
+	.page_flip = drm_atomic_helper_page_flip,
+	.atomic_duplicate_state = drm_atomic_helper_crtc_duplicate_state,
+	.atomic_destroy_state = drm_atomic_helper_crtc_destroy_state,
+	.enable_vblank = x2100_dp_enable_vblank,
+	.disable_vblank = x2100_dp_disable_vblank,
+	.get_vblank_counter = x2100_dp_get_vblank_counter,
+};
+
+static int x2100_dp_plane_atomic_check(struct drm_plane *plane,
+				       struct drm_atomic_commit *state)
+{
+	struct drm_plane_state *ps = drm_atomic_get_new_plane_state(state, plane);
+	struct x2100 *x = container_of(plane->dev, struct x2100, drm);
+	struct drm_framebuffer *fb = ps->fb;
+	dma_addr_t addr;
+
+	if (!fb)
+		return 0;
+	if (fb->format->format != DRM_FORMAT_XRGB8888 ||
+	    fb->width != 1920 || fb->height != 1080)
+		return -EINVAL;
+	addr = drm_fb_dma_get_gem_addr(fb, ps, 0);
+	if ((u64)addr >> 32)
+		return -EINVAL;
+	dev_info(x->drm.dev, "DP ext check fb %ux%u addr %pad\n",
+		 fb->width, fb->height, &addr);
+	return 0;
+}
+
+static void x2100_dp_plane_atomic_update(struct drm_plane *plane,
+					 struct drm_atomic_commit *state)
+{
+	struct x2100 *x = container_of(plane->dev, struct x2100, drm);
+
+	/* set_fb touches DPP2 MMIO: only safe after modeset work
+	 * powered/programmed the block. */
+	if (x->dp_trained && plane->state->fb && t2s_dp_ext_set_fb)
+		t2s_dp_ext_set_fb(drm_fb_dma_get_gem_addr(plane->state->fb,
+							  plane->state, 0),
+				  plane->state->fb->pitches[0],
+				  plane->state->fb->height);
+}
+
+static void x2100_dp_plane_atomic_disable(struct drm_plane *plane,
+					  struct drm_atomic_commit *state)
+{
+}
+
+static const struct drm_plane_helper_funcs x2100_dp_plane_helper = {
+	.atomic_check = x2100_dp_plane_atomic_check,
+	.atomic_update = x2100_dp_plane_atomic_update,
+	.atomic_disable = x2100_dp_plane_atomic_disable,
+};
+
+static const struct drm_plane_funcs x2100_dp_plane_funcs = {
+	.update_plane = drm_atomic_helper_update_plane,
+	.disable_plane = drm_atomic_helper_disable_plane,
+	.destroy = drm_plane_cleanup,
+	.reset = drm_atomic_helper_plane_reset,
+	.atomic_duplicate_state = drm_atomic_helper_plane_duplicate_state,
+	.atomic_destroy_state = drm_atomic_helper_plane_destroy_state,
+};
+
+static void x2100_dp_enc_enable(struct drm_encoder *encoder) {}
+static void x2100_dp_enc_disable(struct drm_encoder *encoder) {}
+
+static const struct drm_encoder_helper_funcs x2100_dp_enc_helper = {
+	.enable = x2100_dp_enc_enable,
+	.disable = x2100_dp_enc_disable,
+};
+
+static const struct drm_encoder_funcs x2100_dp_enc_funcs = {
+	.destroy = drm_encoder_cleanup,
+};
+
+
+static int x2100_dp_get_modes(struct drm_connector *c)
+{
+	u8 edid[128];
+	int count = 0;
+
+	if (t2s_dp_ext_edid && t2s_dp_ext_edid(edid) == 0) {
+		struct drm_display_mode *m, *tmp;
+		int kept = 0;
+
+		count = drm_add_edid_modes(c, (struct edid *)edid);
+		/* Our SST timing is fixed 1080p60: prune everything else. */
+		list_for_each_entry_safe(m, tmp, &c->modes, head) {
+			if (m->hdisplay == 1920 && m->vdisplay == 1080 &&
+			    m->clock >= 100000 && m->clock <= 200000)
+				kept++;
+			else
+				drm_mode_destroy(c->dev, m);
+		}
+		count = kept;
+	}
+	dev_info(c->dev->dev, "DP get_modes: edid count=%d\n", count);
+	dev_info(c->dev->dev, "DP get_modes: fallback check count=%d\n", count);
+	if (!count) {
+		struct drm_display_mode *m;
+
+		m = drm_cvt_mode(c->dev, 1920, 1080, 60, false, false, false);
+		dev_info(c->dev->dev, "DP get_modes: cvt=%p\n", m);
+		if (m) {
+			m->type = DRM_MODE_TYPE_DRIVER |
+				DRM_MODE_TYPE_PREFERRED;
+			drm_mode_probed_add(c, m);
+			count = 1;
+		}
+	}
+	dev_info(c->dev->dev, "DP get_modes done count=%d\n", count);
+	return count;
+}
+
+static enum drm_connector_status x2100_dp_detect(struct drm_connector *c,
+						  bool force)
+{
+	return x2100_dp_ready() ? connector_status_connected :
+				  connector_status_disconnected;
+}
+
+static const struct drm_connector_helper_funcs x2100_dp_conn_helper = {
+	.get_modes = x2100_dp_get_modes,
+};
+
+static const struct drm_connector_funcs x2100_dp_conn_funcs = {
+	.detect = x2100_dp_detect,
+	.reset = drm_atomic_helper_connector_reset,
+	.fill_modes = drm_helper_probe_single_connector_modes,
+	.destroy = drm_connector_cleanup,
+	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state,
+	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state,
+};
+
+static int x2100_probe(struct platform_device *pdev)
+{
+	struct device *dev = &pdev->dev;
+	struct x2100 *x;
+	int ret, irq_fs, irq_fd;
+
+	ret = of_reserved_mem_device_init(dev);
+	if (ret)
+		return dev_err_probe(dev, ret, "memory-region (shared-dma-pool) missing\n");
+	ret = dma_coerce_mask_and_coherent(dev, DMA_BIT_MASK(64)); /* buffers/imports may live >4GiB (swiotlb) */
+	if (ret)
+		return ret;
+
+	x = devm_drm_dev_alloc(dev, &x2100_driver, struct x2100, drm);
+	if (IS_ERR(x))
+		return PTR_ERR(x);
+
+	x->decon = devm_platform_ioremap_resource(pdev, 0);
+	if (IS_ERR(x->decon))
+		return PTR_ERR(x->decon);
+	x->dma = devm_platform_ioremap_resource(pdev, 1);
+	if (IS_ERR(x->dma))
+		return PTR_ERR(x->dma);
+
+	{
+		struct resource *r = platform_get_resource(pdev, IORESOURCE_MEM, 2);
+
+		/* Plain ioremap, not devm_ioremap_resource: the backlight
+		 * driver owns the same DSIM window via its DT node and has
+		 * already requested the region (-EBUSY otherwise). Register
+		 * mappings are shared read/write; both drivers only touch
+		 * the command FIFO registers. */
+		if (r) {
+			x->dsim = ioremap(r->start, resource_size(r));
+			if (!x->dsim)
+				dev_warn(dev, "DSIM map failed, no refresh switching\n");
+		}
+	}
+	/* LK leaves the panel at 60 Hz (TE counter measured on hardware). */
+	x->cur_refresh = 60;
+	x->want_refresh = 60;
+	INIT_WORK(&x->refresh_work, x2100_refresh_work);
+	INIT_DELAYED_WORK(&x->dp_modeset_work, x2100_dp_modeset_work);
+	hrtimer_setup(&x->dp_vbl_timer, x2100_dp_vbl_timer,
+		    CLOCK_MONOTONIC, HRTIMER_MODE_REL);
+
+	x->boot_base = readl(x->dma + DMA_BASEADDR_Y8);
+	x->boot_size = readl(x->dma + DMA_SRC_SIZE);
+	{
+		u32 bw = (x->boot_size & 0xffff) * 4;
+		u32 bh = x->boot_size >> 16;
+
+		x->boot_bytes = (size_t)bw * bh;
+		if (bw >= (u32)W * 4 && bh >= (u32)H &&
+		    x->boot_bytes <= 16 * 1024 * 1024) {
+			x->boot_map = ioremap(x->boot_base, x->boot_bytes);
+			if (!x->boot_map)
+				dev_warn(dev, "boot fb map failed, no blanking\n");
+			else
+				dev_info(dev, "boot fb blanking ready: %08x %zu bytes\n",
+					 x->boot_base, x->boot_bytes);
+		}
+	}
+
+	ret = drmm_mode_config_init(&x->drm);
+	if (ret)
+		return ret;
+	x->drm.mode_config.min_width = 320;
+	x->drm.mode_config.max_width = 1920;
+	x->drm.mode_config.min_height = 200;
+	x->drm.mode_config.max_height = H;
+	x->drm.mode_config.funcs = &x2100_mode_funcs;
+
+	ret = drm_vblank_init(&x->drm, 2);
+	if (ret)
+		return ret;
+
+	ret = drm_connector_init(&x->drm, &x->conn, &x2100_conn_funcs,
+				 DRM_MODE_CONNECTOR_DSI);
+	if (ret)
+		return ret;
+	drm_connector_helper_add(&x->conn, &x2100_conn_helper);
+
+	ret = drm_simple_display_pipe_init(&x->drm, &x->pipe, &x2100_pipe_funcs,
+					   x2100_formats,
+					   ARRAY_SIZE(x2100_formats), NULL,
+					   &x->conn);
+	if (ret)
+		return ret;
+
+	ret = drm_connector_init(&x->drm, &x->conn2, &x2100_dp_conn_funcs,
+				 DRM_MODE_CONNECTOR_DisplayPort);
+	if (ret)
+		return ret;
+	drm_connector_helper_add(&x->conn2, &x2100_dp_conn_helper);
+
+	ret = drm_crtc_init_with_planes(&x->drm, &x->crtc2, &x->plane2, NULL,
+					&x2100_dp_crtc_funcs, NULL);
+	if (ret)
+		return ret;
+	drm_crtc_helper_add(&x->crtc2, &x2100_dp_crtc_helper);
+
+	ret = drm_universal_plane_init(&x->drm, &x->plane2, 1, &x2100_dp_plane_funcs,
+			     x2100_formats, ARRAY_SIZE(x2100_formats), NULL,
+			     DRM_PLANE_TYPE_PRIMARY, NULL);
+	if (ret)
+		return ret;
+	drm_plane_helper_add(&x->plane2, &x2100_dp_plane_helper);
+	x->plane2.possible_crtcs = drm_crtc_mask(&x->crtc2);
+
+	ret = drm_encoder_init(&x->drm, &x->enc2, &x2100_dp_enc_funcs,
+			       DRM_MODE_ENCODER_NONE, NULL);
+	if (ret)
+		return ret;
+	drm_encoder_helper_add(&x->enc2, &x2100_dp_enc_helper);
+	x->enc2.possible_crtcs = drm_crtc_mask(&x->crtc2);
+	ret = drm_connector_attach_encoder(&x->conn2, &x->enc2);
+	if (ret)
+		return ret;
+
+	drm_mode_config_reset(&x->drm);
+	x2100_inst = x;
+	platform_set_drvdata(pdev, x);
+
+	/* IRQs last: the handlers use the CRTC and vblank state set up above. */
+	irq_fs = platform_get_irq_byname(pdev, "frame-start");
+	if (irq_fs < 0)
+		return irq_fs;
+	irq_fd = platform_get_irq_byname(pdev, "frame-done");
+	if (irq_fd < 0)
+		return irq_fd;
+	ret = devm_request_irq(dev, irq_fs, x2100_irq_fs, 0,
+			       "x2100-frame-start", x);
+	if (ret)
+		return dev_err_probe(dev, ret, "frame-start irq\n");
+	ret = devm_request_irq(dev, irq_fd, x2100_irq_fd, 0,
+			       "x2100-frame-done", x);
+	if (ret)
+		return dev_err_probe(dev, ret, "frame-done irq\n");
+
+	ret = drm_dev_register(&x->drm, 0);
+	if (ret)
+		return ret;
+	dev_info(dev, "scanout driver registered (frame-start irq %d, frame-done irq %d, boot dma %08x/%08x)\n",
+		 irq_fs, irq_fd, x->boot_base, x->boot_size);
+	return 0;
+}
+
+static void x2100_remove(struct platform_device *pdev)
+{
+	struct x2100 *x = platform_get_drvdata(pdev);
+
+	cancel_work_sync(&x->refresh_work);
+	if (x->boot_map)
+		iounmap(x->boot_map);
+	if (x->dsim)
+		iounmap(x->dsim);
+	drm_dev_unplug(&x->drm);
+	drm_atomic_helper_shutdown(&x->drm);
+}
+
+static const struct of_device_id x2100_of[] = {
+	{ .compatible = "tom,exynos2100-scanout" },
+	{ }
+};
+MODULE_DEVICE_TABLE(of, x2100_of);
+
+static void x2100_shutdown(struct platform_device *pdev)
+{
+	struct x2100 *x = platform_get_drvdata(pdev);
+
+	cancel_work_sync(&x->refresh_work);
+	x2100_panel_sleep(x);
+	x2100_blank_boot_buffer(x);
+}
+
+static struct platform_driver x2100_pdrv = {
+	.probe = x2100_probe,
+	.remove = x2100_remove,
+	.shutdown = x2100_shutdown,
+	.driver = { .name = "exynos2100-scanout", .of_match_table = x2100_of },
+};
+module_platform_driver(x2100_pdrv);
+
+MODULE_DESCRIPTION("Exynos2100 DECON0/DPP1 scanout-only DRM driver");
+MODULE_LICENSE("GPL");
diff --git a/drivers/gpu/drm/panfrost/panfrost_device.h b/drivers/gpu/drm/panfrost/panfrost_device.h
index 1fe1554f2..39f5f9729 100644
--- a/drivers/gpu/drm/panfrost/panfrost_device.h
+++ b/drivers/gpu/drm/panfrost/panfrost_device.h
@@ -12,6 +12,9 @@
 #include <linux/spinlock.h>
