// SPDX-License-Identifier: GPL-2.0
/*
 * Backend without hardware: the scanout buffer is vmalloc memory and every
 * hook only logs. It reports the built-in test EDID.
 */

#include <linux/device.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>

#include <drm/drm_edid.h>
#include <drm/drm_rect.h>

#include "p3s_dpkms.h"

#define DUMMY_WIDTH	1920
#define DUMMY_HEIGHT	1080
#define DUMMY_PITCH	(DUMMY_WIDTH * 4)
#define DUMMY_SIZE	(DUMMY_PITCH * DUMMY_HEIGHT)
/* What DECON2 is planned to do (design section 3), so modes match it. */
#define DUMMY_MAX_KHZ	148500

static bool connected = true;
module_param(connected, bool, 0644);
MODULE_PARM_DESC(connected, "dummy backend: report a sink as connected");

struct p3s_dummy {
	void *buf;
	unsigned long flushes;
	enum drm_connector_status last_status;
};

/*
 * Log the middle of seven equal columns of the top line, so a test pattern can
 * be recognised without a display.
 */
static void p3s_dummy_sample(struct p3s_backend *be, const char *what)
{
	struct p3s_dummy *d = be->priv;
	const u32 *line = d->buf;
	u32 s[7];
	int i;

	for (i = 0; i < ARRAY_SIZE(s); i++)
		s[i] = line[(2 * i + 1) * DUMMY_WIDTH / 14] & 0xffffff;

	dev_info(be->dev, "dummy: %s: line 0 %06x %06x %06x %06x %06x %06x %06x\n",
		 what, s[0], s[1], s[2], s[3], s[4], s[5], s[6]);
}

static int p3s_dummy_init(struct p3s_backend *be)
{
	struct p3s_dummy *d;

	d = kzalloc_obj(*d);
	if (!d)
		return -ENOMEM;

	d->buf = vzalloc(DUMMY_SIZE);
	if (!d->buf) {
		kfree(d);
		return -ENOMEM;
	}
	d->last_status = connector_status_unknown;
	be->priv = d;

	return 0;
}

static void p3s_dummy_fini(struct p3s_backend *be)
{
	struct p3s_dummy *d = be->priv;

	dev_info(be->dev, "dummy: fini after %lu flushes\n", d->flushes);
	vfree(d->buf);
	kfree(d);
}

static int p3s_dummy_scanout_map(struct p3s_backend *be, struct p3s_scanout *so)
{
	struct p3s_dummy *d = be->priv;

	so->vaddr = d->buf;
	so->pitch = DUMMY_PITCH;
	so->size = DUMMY_SIZE;
	so->width = DUMMY_WIDTH;
	so->height = DUMMY_HEIGHT;

	return 0;
}

static enum drm_connector_status p3s_dummy_detect(struct p3s_backend *be)
{
	struct p3s_dummy *d = be->priv;
	enum drm_connector_status status;

	status = READ_ONCE(connected) ? connector_status_connected :
					connector_status_disconnected;
	if (status != d->last_status) {
		dev_info(be->dev, "dummy: detect: %s\n",
			 drm_get_connector_status_name(status));
		d->last_status = status;
	}

	return status;
}

static const struct drm_edid *p3s_dummy_get_edid(struct p3s_backend *be,
						 struct drm_connector *connector)
{
	dev_info(be->dev, "dummy: get_edid\n");

	return drm_edid_alloc(p3s_test_edid, p3s_test_edid_size);
}

static enum drm_mode_status
p3s_dummy_mode_valid(struct p3s_backend *be,
		     const struct drm_display_mode *mode)
{
	return mode->clock > DUMMY_MAX_KHZ ? MODE_CLOCK_HIGH : MODE_OK;
}

static int p3s_dummy_enable(struct p3s_backend *be,
			    const struct drm_display_mode *mode)
{
	dev_info(be->dev, "dummy: enable " DRM_MODE_FMT "\n",
		 DRM_MODE_ARG(mode));
	p3s_dummy_sample(be, "enable");

	return 0;
}

static void p3s_dummy_disable(struct p3s_backend *be)
{
	struct p3s_dummy *d = be->priv;

	dev_info(be->dev, "dummy: disable after %lu flushes\n", d->flushes);
}

static void p3s_dummy_flush(struct p3s_backend *be, const struct drm_rect *rect)
{
	struct p3s_dummy *d = be->priv;

	d->flushes++;
	dev_info_ratelimited(be->dev, "dummy: flush %lu " DRM_RECT_FMT "\n",
			     d->flushes, DRM_RECT_ARG(rect));
}

const struct p3s_backend_ops p3s_dummy_ops = {
	.name		= "dummy",
	.init		= p3s_dummy_init,
	.fini		= p3s_dummy_fini,
	.scanout_map	= p3s_dummy_scanout_map,
	.detect		= p3s_dummy_detect,
	.get_edid	= p3s_dummy_get_edid,
	.mode_valid	= p3s_dummy_mode_valid,
	.enable		= p3s_dummy_enable,
	.disable	= p3s_dummy_disable,
	.flush		= p3s_dummy_flush,
};
