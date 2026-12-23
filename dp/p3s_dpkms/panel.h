/* SPDX-License-Identifier: GPL-2.0 */
/*
 * The phone's own panel (DECON0, window 2, DMA channel 1) as a second pipe of
 * p3s_dpkms, with panel=1. The hardware is taken over from simpledrm, which the
 * bootloader left running.
 */
#ifndef P3S_PANEL_H
#define P3S_PANEL_H

#include <linux/spinlock.h>
#include <linux/timer.h>
#include <linux/types.h>

#include <drm/drm_connector.h>
#include <drm/drm_crtc.h>
#include <drm/drm_encoder.h>
#include <drm/drm_plane.h>

struct backlight_device;
struct clk_bulk_data;
struct device;
struct device_link;
struct drm_gem_object;
struct drm_mode_config_helper_funcs;
struct platform_device;

#define P3S_PANEL_WIDTH		1440
#define P3S_PANEL_HEIGHT	3200

#define P3S_PANEL_DOMAINS	3
/* scanned now, requested next, one being added */
#define P3S_PANEL_HELD		4

struct p3s_panel {
	struct drm_plane plane;
	struct drm_crtc crtc;
	struct drm_encoder encoder;
	struct drm_connector connector;

	struct device *dev;
	struct device *pd_dev[P3S_PANEL_DOMAINS];
	struct device_link *pd_link[P3S_PANEL_DOMAINS];
	struct clk_bulk_data *clks;
	int num_clks;
	/* simpledrm is gone: clocks and domains stay on until reboot */
	bool taken;
	/* puts the panel to sleep and wakes it; may be NULL */
	struct backlight_device *bl;

	void __iomem *main;	/* DECON0 */
	void __iomem *win;
	void __iomem *wincon;
	void __iomem *dma;	/* DMA channel 1 */
	void *splash;		/* the bootloader's buffer */

	/* DMA channel 1 as found: what the splash is shown with */
	u32 in_ctrl, src_size, src_offset, img_size;

	int irq;
	bool running;		/* between CRTC start and stop */
	bool parked;		/* the splash is latched */
	bool stormed;		/* interrupt line disabled for good */
	unsigned int irqs, irqs_seen;
	unsigned long storm_jiffy;
	unsigned int storm_count;
	struct timer_list watchdog;

	/* base and event, taken inside drm->event_lock */
	u32 base;		/* last address requested */
	struct drm_pending_vblank_event *event;	/* waits for base */
	unsigned long event_jiffies;

	/* commit tail and remove only: buffers the DMA may still read */
	struct {
		struct drm_gem_object *obj;
		u32 addr;
	} held[P3S_PANEL_HELD];
};

extern const struct drm_mode_config_helper_funcs p3s_panel_mode_config_helpers;

/* Probe steps 1-3: nothing is written, simpledrm stays in charge. */
int p3s_panel_hw_init(struct p3s_panel *p, struct platform_device *pdev);

/* Primary plane and CRTC; before drm_vblank_init(). */
int p3s_panel_crtc_init(struct p3s_panel *p, struct drm_device *drm);

/* What can fail, then step 4: simpledrm is removed. */
int p3s_panel_takeover(struct p3s_panel *p, struct drm_device *drm);

/* Encoder and DSI connector; only after the takeover. */
int p3s_panel_output_init(struct p3s_panel *p, struct drm_device *drm);

/* After the display was shut down: awake, black splash with a blue bar. */
void p3s_panel_remove(struct p3s_panel *p);

#endif
