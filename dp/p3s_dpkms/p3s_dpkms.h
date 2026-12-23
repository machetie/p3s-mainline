/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Interface between the KMS part of p3s_dpkms (drv.c) and the code that drives
 * a display (backend_*.c). The KMS part never touches hardware.
 */
#ifndef P3S_DPKMS_H
#define P3S_DPKMS_H

#include <linux/types.h>

#include <drm/drm_connector.h>
#include <drm/drm_modes.h>

struct device;
struct drm_edid;
struct drm_rect;
struct p3s_backend;

/*
 * The fixed buffer the hardware scans out: linear XRGB8888, CPU mapped. Only
 * modes of exactly width x height are offered to userspace.
 */
struct p3s_scanout {
	void *vaddr;		/* kernel virtual address */
	unsigned int pitch;	/* bytes per line */
	size_t size;		/* bytes, at least pitch * height */
	unsigned int width;
	unsigned int height;
};

/*
 * All hooks but vblank_ctrl() run in process context and may sleep. enable(),
 * disable() and flush() are called from the atomic commit tail, enable() also
 * from the retry work.
 */
struct p3s_backend_ops {
	const char *name;

	/* Acquire resources. Called once, before any other hook. */
	int (*init)(struct p3s_backend *be);

	/*
	 * Release what init() acquired, including the scanout buffer. Called
	 * after the display has been disabled; only if init() succeeded.
	 */
	void (*fini)(struct p3s_backend *be);

	/* Describe the scanout buffer. Called once, after init(). */
	int (*scanout_map)(struct p3s_backend *be, struct p3s_scanout *so);

	/* Is a sink attached? Polled every 10 s and on each probe. */
	enum drm_connector_status (*detect)(struct p3s_backend *be);

	/*
	 * Return the sink's EDID, or NULL. The caller frees it with
	 * drm_edid_free().
	 */
	const struct drm_edid *(*get_edid)(struct p3s_backend *be,
					   struct drm_connector *connector);

	/*
	 * Optional: reject modes the link or the pipeline cannot do. The size
	 * check against the scanout buffer is already done.
	 */
	enum drm_mode_status (*mode_valid)(struct p3s_backend *be,
					   const struct drm_display_mode *mode);

	/*
	 * Bring up the link and start scanning out the buffer with @mode. The
	 * buffer already holds the first frame: the commit copies it (and calls
	 * flush()) before it calls enable().
	 */
	int (*enable)(struct p3s_backend *be,
		      const struct drm_display_mode *mode);

	/* Stop scanout. Only called after a successful enable(). */
	void (*disable)(struct p3s_backend *be);

	/*
	 * @rect (scanout buffer coordinates) has new pixels. Also called while
	 * disabled.
	 */
	void (*flush)(struct p3s_backend *be, const struct drm_rect *rect);

	/*
	 * Optional: a backend with this hook reports each frame with
	 * p3s_dpkms_vblank(). Called after a successful enable(): true if the
	 * reports are coming. They must have stopped when disable() returns.
	 */
	bool (*has_vblank)(struct p3s_backend *be);

	/*
	 * Optional: DRM starts (@on) or stops needing the reports. Called with
	 * interrupts off under DRM's vblank locks: must not sleep or call
	 * p3s_dpkms_vblank().
	 */
	void (*vblank_ctrl)(struct p3s_backend *be, bool on);
};

struct p3s_backend {
	const struct p3s_backend_ops *ops;
	struct device *dev;
	void *priv;
	bool vblank;		/* the vblank parameter, set before init() */
};

/* For a backend that learns of a hotplug itself; process context only. */
void p3s_dpkms_hotplug(struct p3s_backend *be);

/* A frame has started. Safe in hard interrupt context. */
void p3s_dpkms_vblank(struct p3s_backend *be);

extern const struct p3s_backend_ops p3s_dummy_ops;
extern const struct p3s_backend_ops p3s_decon2_ops;

extern const u8 p3s_test_edid[];
extern const size_t p3s_test_edid_size;

#endif
