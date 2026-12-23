// SPDX-License-Identifier: GPL-2.0
/*
 * p3s DisplayPort KMS driver: one CRTC, one XRGB8888 primary plane, one
 * encoder and one DisplayPort connector. Userspace renders into shmem GEM
 * buffers; damaged rectangles are copied by the CPU into the backend's fixed
 * scanout buffer. Modelled on drivers/gpu/drm/sysfb/.
 *
 * A backend with a frame interrupt (has_vblank) gets DRM vblank support: vblank
 * is on while the backend runs, and a flip event is sent at the next frame. The
 * interrupt itself is on only while DRM holds vblank enabled (vblank_ctrl).
 * While vblank is off (backend not running, or no interrupt) each event is sent
 * at once, so userspace never waits for a counter that does not move. Without
 * the hook drm_vblank_init() is not called and the commit tail sends the events
 * (drm_atomic_helper_fake_vblank()). The copy into the single scanout buffer is
 * not synchronised to the frame, so flips may still tear.
 *
 * Plane, CRTC, encoder, connector, backend and start state form one pipe
 * (struct p3s_pipe). With panel=1 the driver binds to the display node instead
 * of its own platform device, takes the phone panel over from simpledrm as a
 * second pipe (panel.c), and the GEM buffers are physically contiguous DMA
 * buffers instead of shmem; the DP copy into its scanout buffer is the same.
 *
 * With panel=1 fbdev=1 and no monitor the console is the size of the panel. A
 * monitor present at load makes the console the size common to both; one
 * plugged in later is left alone, its mode being wider than the console buffer.
 */

#include <linux/iosys-map.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/string.h>
#include <linux/workqueue.h>

#include <drm/clients/drm_client_setup.h>
#include <drm/drm_atomic.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_connector.h>
#include <drm/drm_crtc.h>
#include <drm/drm_damage_helper.h>
#include <drm/drm_drv.h>
#include <drm/drm_edid.h>
#include <drm/drm_encoder.h>
#include <drm/drm_fbdev_dma.h>
#include <drm/drm_fbdev_shmem.h>
#include <drm/drm_format_helper.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_framebuffer.h>
#include <drm/drm_gem_atomic_helper.h>
#include <drm/drm_gem_dma_helper.h>
#include <drm/drm_gem_framebuffer_helper.h>
#include <drm/drm_gem_shmem_helper.h>
#include <drm/drm_managed.h>
#include <drm/drm_modeset_helper_vtables.h>
#include <drm/drm_plane.h>
#include <drm/drm_print.h>
#include <drm/drm_probe_helper.h>
#include <drm/drm_rect.h>
#include <drm/drm_vblank.h>

#include "p3s_dpkms.h"
#include "panel.h"

#define P3S_NAME	"p3s-dpkms"

/* backend start retries after a failed enable: 1, 2, 4, 4, 4 s apart */
#define P3S_RETRIES	5

static char *backend = "dummy";
module_param(backend, charp, 0444);
MODULE_PARM_DESC(backend, "display backend: dummy (default) or decon2");

static bool fbdev;
module_param(fbdev, bool, 0444);
MODULE_PARM_DESC(fbdev, "create an fbdev console (may enable the display)");

static bool vblank = true;
module_param(vblank, bool, 0444);
MODULE_PARM_DESC(vblank, "DRM vblank from the backend's frame interrupt (default 1); 0: no interrupt, flip events sent at once");

static bool panel;
module_param(panel, bool, 0444);
MODULE_PARM_DESC(panel, "take over the phone panel from simpledrm, DMA GEM buffers (default 0); needs CONFIG_DRM_GEM_DMA_HELPER");

static bool panel_dry;
module_param(panel_dry, bool, 0444);
MODULE_PARM_DESC(panel_dry, "panel=1: hold the clocks and domains, check, and stop before the takeover (default 0)");

/* One display path, from the primary plane to the connector, and its backend. */
struct p3s_pipe {
	struct drm_device *drm;
	struct drm_plane plane;
	struct drm_crtc crtc;
	struct drm_encoder encoder;
	struct drm_connector connector;

	struct p3s_backend be;
	struct p3s_scanout so;

	/*
	 * Serialises backend enable() and disable() between the commit tail and
	 * the retry work, and protects the fields below. The work takes no
	 * modeset lock: atomic_disable waits for it while those are held.
	 */
	struct mutex lock;
	struct delayed_work retry;
	struct drm_display_mode mode;	/* for the retry */
	bool crtc_on;			/* the CRTC wants the backend running */
	bool backend_running;		/* backend enable() succeeded */
	unsigned int tries;		/* retries made */
};

struct p3s_dpkms {
	struct drm_device drm;
	struct p3s_pipe dp;		/* the external monitor */
	/* panel=1 only */
	struct p3s_panel lcd;
	bool registered;
};

void p3s_dpkms_hotplug(struct p3s_backend *be)
{
	struct p3s_pipe *p = container_of(be, struct p3s_pipe, be);

	drm_kms_helper_hotplug_event(p->drm);
}

void p3s_dpkms_vblank(struct p3s_backend *be)
{
	struct p3s_pipe *p = container_of(be, struct p3s_pipe, be);

	/* ignored while vblank is off */
	drm_crtc_handle_vblank(&p->crtc);
}

/* After a successful backend enable(). */
static void p3s_vblank_on(struct p3s_pipe *p)
{
	if (p->be.ops->has_vblank && p->be.ops->has_vblank(&p->be))
		drm_crtc_vblank_on(&p->crtc);
}

/* Backend start retry */

static void p3s_retry_schedule(struct p3s_pipe *p)
{
	schedule_delayed_work(&p->retry,
			      secs_to_jiffies(1U << min(p->tries, 2U)));
}

static void p3s_retry_work(struct work_struct *work)
{
	struct p3s_pipe *p = container_of(to_delayed_work(work),
					  struct p3s_pipe, retry);
	int idx, ret;

	if (!drm_dev_enter(p->drm, &idx))
		return;
	mutex_lock(&p->lock);

	if (!p->crtc_on || p->backend_running)
		goto out;
	if (READ_ONCE(p->connector.status) == connector_status_disconnected) {
		drm_info(p->drm, "backend retry: sink gone, giving up\n");
		goto out;
	}

	p->tries++;
	ret = p->be.ops->enable(&p->be, &p->mode);
	p->backend_running = !ret;
	drm_info(p->drm, "backend retry %u/%u: %d\n", p->tries,
		 P3S_RETRIES, ret);
	if (!ret) {
		p3s_vblank_on(p);
		goto out;
	}
	if (p->tries < P3S_RETRIES)
		p3s_retry_schedule(p);
	else
		drm_err(p->drm, "backend still not running, giving up; turn the output off and on\n");
out:
	mutex_unlock(&p->lock);
	drm_dev_exit(idx);
}

/* Plane */

static int p3s_plane_atomic_check(struct drm_plane *plane,
				  struct drm_atomic_commit *state)
{
	struct drm_plane_state *new_state =
		drm_atomic_get_new_plane_state(state, plane);
	struct drm_crtc_state *crtc_state = NULL;

	if (new_state->crtc)
		crtc_state = drm_atomic_get_new_crtc_state(state,
							   new_state->crtc);

	return drm_atomic_helper_check_plane_state(new_state, crtc_state,
						   DRM_PLANE_NO_SCALING,
						   DRM_PLANE_NO_SCALING,
						   false, false);
}

static void p3s_plane_atomic_update(struct drm_plane *plane,
				    struct drm_atomic_commit *state)
{
	struct p3s_pipe *p = container_of(plane, struct p3s_pipe, plane);
	struct drm_plane_state *old_state =
		drm_atomic_get_old_plane_state(state, plane);
	struct drm_plane_state *new_state =
		drm_atomic_get_new_plane_state(state, plane);
	struct drm_shadow_plane_state *shadow =
		to_drm_shadow_plane_state(new_state);
	struct drm_framebuffer *fb = new_state->fb;
	struct drm_atomic_helper_damage_iter iter;
	struct drm_rect damage, src;
	int x, y, idx;

	if (!fb || !new_state->visible)
		return;

	/*
	 * Copy even while the backend is not running: this only writes the
	 * fixed scanout buffer, which thereby holds the latest frame for a
	 * successful retry. Damage-only updates would leave it stale otherwise.
	 */
	if (drm_gem_fb_begin_cpu_access(fb, DMA_FROM_DEVICE))
		return;

	if (!drm_dev_enter(plane->dev, &idx))
		goto out_end_cpu_access;

	/*
	 * src and dst were clipped to the CRTC by the atomic check, but the
	 * damage iterator works on the unclipped source: a plane larger than
	 * the CRTC must not be copied past the scanout buffer.
	 */
	x = new_state->src.x1 >> 16;
	y = new_state->src.y1 >> 16;
	drm_rect_init(&src, x, y, drm_rect_width(&new_state->dst),
		      drm_rect_height(&new_state->dst));

	drm_atomic_helper_damage_iter_init(&iter, old_state, new_state);
	drm_atomic_for_each_plane_damage(&iter, &damage) {
		struct iosys_map dst = IOSYS_MAP_INIT_VADDR(p->so.vaddr);
		struct drm_rect clip;

		/* The damage is in fb coordinates. */
		if (!drm_rect_intersect(&damage, &src))
			continue;
		clip = damage;
		drm_rect_translate(&clip, new_state->dst.x1 - x,
				   new_state->dst.y1 - y);

		iosys_map_incr(&dst, drm_fb_clip_offset(p->so.pitch, fb->format,
							&clip));
		drm_fb_memcpy(&dst, &p->so.pitch, shadow->data, fb, &damage);
		p->be.ops->flush(&p->be, &clip);
	}

	drm_dev_exit(idx);
out_end_cpu_access:
	drm_gem_fb_end_cpu_access(fb, DMA_FROM_DEVICE);
}

/* Only reached when the CRTC goes off: leave the scanout buffer black. */
static void p3s_plane_atomic_disable(struct drm_plane *plane,
				     struct drm_atomic_commit *state)
{
	struct p3s_pipe *p = container_of(plane, struct p3s_pipe, plane);
	struct drm_rect full = DRM_RECT_INIT(0, 0, p->so.width, p->so.height);
	int idx;

	if (!drm_dev_enter(plane->dev, &idx))
		return;

	memset(p->so.vaddr, 0, (size_t)p->so.pitch * p->so.height);
	p->be.ops->flush(&p->be, &full);

	drm_dev_exit(idx);
}

static const struct drm_plane_helper_funcs p3s_plane_helper_funcs = {
	DRM_GEM_SHADOW_PLANE_HELPER_FUNCS,
	.atomic_check	= p3s_plane_atomic_check,
	.atomic_update	= p3s_plane_atomic_update,
	.atomic_disable	= p3s_plane_atomic_disable,
};

static const struct drm_plane_funcs p3s_plane_funcs = {
	.update_plane	= drm_atomic_helper_update_plane,
	.disable_plane	= drm_atomic_helper_disable_plane,
	.destroy	= drm_plane_cleanup,
	DRM_GEM_SHADOW_PLANE_FUNCS,
};

/* CRTC */

static enum drm_mode_status
p3s_crtc_mode_valid(struct drm_crtc *crtc, const struct drm_display_mode *mode)
{
	struct p3s_pipe *p = container_of(crtc, struct p3s_pipe, crtc);

	if (mode->hdisplay != p->so.width || mode->vdisplay != p->so.height)
		return MODE_BAD;
	if (p->be.ops->mode_valid)
		return p->be.ops->mode_valid(&p->be, mode);

	return MODE_OK;
}

static int p3s_crtc_atomic_check(struct drm_crtc *crtc,
				 struct drm_atomic_commit *state)
{
	struct drm_crtc_state *new_state =
		drm_atomic_get_new_crtc_state(state, crtc);

	if (!new_state->enable)
		return 0;

	return drm_atomic_helper_check_crtc_primary_plane(new_state);
}

static void p3s_crtc_atomic_enable(struct drm_crtc *crtc,
				   struct drm_atomic_commit *state)
{
	struct p3s_pipe *p = container_of(crtc, struct p3s_pipe, crtc);
	struct drm_crtc_state *new_state =
		drm_atomic_get_new_crtc_state(state, crtc);
	int idx, ret;

	if (!drm_dev_enter(crtc->dev, &idx))
		return;

	mutex_lock(&p->lock);
	p->crtc_on = true;
	p->tries = 0;
	drm_mode_copy(&p->mode, &new_state->adjusted_mode);
	ret = p->be.ops->enable(&p->be, &p->mode);
	p->backend_running = !ret;
	if (ret) {
		/* atomic_enable cannot report it: the CRTC stays active */
		drm_err(crtc->dev, "backend enable failed: %d, will retry\n",
			ret);
		p3s_retry_schedule(p);
	} else {
		p3s_vblank_on(p);
	}
	mutex_unlock(&p->lock);

	drm_dev_exit(idx);
}

/* Not under drm_dev_enter(): this must still run during driver removal. */
static void p3s_crtc_atomic_disable(struct drm_crtc *crtc,
				    struct drm_atomic_commit *state)
{
	struct p3s_pipe *p = container_of(crtc, struct p3s_pipe, crtc);

	mutex_lock(&p->lock);
	p->crtc_on = false;
	mutex_unlock(&p->lock);
	/* not under the lock, which the work takes */
	cancel_delayed_work_sync(&p->retry);

	/* sends a still armed flip event; a no-op without drm_vblank_init() */
	if (drm_dev_has_vblank(crtc->dev))
		drm_crtc_vblank_off(crtc);

	mutex_lock(&p->lock);
	if (p->backend_running) {
		p->be.ops->disable(&p->be);
		p->backend_running = false;
	}
	mutex_unlock(&p->lock);
}

/*
 * With vblank support every flip event is sent from here. The commit tail calls
 * this before atomic_enable() and after atomic_disable(), when vblank is off.
 */
static void p3s_crtc_atomic_flush(struct drm_crtc *crtc,
				  struct drm_atomic_commit *state)
{
	struct drm_crtc_state *new_state =
		drm_atomic_get_new_crtc_state(state, crtc);
	struct drm_pending_vblank_event *event = new_state->event;

	if (!drm_dev_has_vblank(crtc->dev) || !event)
		return;
	new_state->event = NULL;

	spin_lock_irq(&crtc->dev->event_lock);
	if (!drm_crtc_vblank_get(crtc))
		drm_crtc_arm_vblank_event(crtc, event);
	else
		drm_crtc_send_vblank_event(crtc, event);
	spin_unlock_irq(&crtc->dev->event_lock);
}

/*
 * DRM calls these with interrupts off under its vblank locks, on the first
 * reference and drm.vblankoffdelay after the last one is dropped.
 */
static int p3s_crtc_enable_vblank(struct drm_crtc *crtc)
{
	struct p3s_pipe *p = container_of(crtc, struct p3s_pipe, crtc);

	if (p->be.ops->vblank_ctrl)
		p->be.ops->vblank_ctrl(&p->be, true);

	return 0;
}

static void p3s_crtc_disable_vblank(struct drm_crtc *crtc)
{
	struct p3s_pipe *p = container_of(crtc, struct p3s_pipe, crtc);

	if (p->be.ops->vblank_ctrl)
		p->be.ops->vblank_ctrl(&p->be, false);
}

static const struct drm_crtc_helper_funcs p3s_crtc_helper_funcs = {
	.mode_valid	= p3s_crtc_mode_valid,
	.atomic_check	= p3s_crtc_atomic_check,
	.atomic_flush	= p3s_crtc_atomic_flush,
	.atomic_enable	= p3s_crtc_atomic_enable,
	.atomic_disable	= p3s_crtc_atomic_disable,
};

static const struct drm_crtc_funcs p3s_crtc_funcs = {
	.reset			= drm_atomic_helper_crtc_reset,
	.destroy		= drm_crtc_cleanup,
	.set_config		= drm_atomic_helper_set_config,
	.page_flip		= drm_atomic_helper_page_flip,
	.atomic_duplicate_state	= drm_atomic_helper_crtc_duplicate_state,
	.atomic_destroy_state	= drm_atomic_helper_crtc_destroy_state,
	.enable_vblank		= p3s_crtc_enable_vblank,
	.disable_vblank		= p3s_crtc_disable_vblank,
};

/* Encoder */

static const struct drm_encoder_funcs p3s_encoder_funcs = {
	.destroy = drm_encoder_cleanup,
};

/* Connector */

static int p3s_connector_get_modes(struct drm_connector *connector)
{
	struct p3s_pipe *p = container_of(connector, struct p3s_pipe,
					  connector);
	const struct drm_edid *drm_edid;
	int count;

	drm_edid = p->be.ops->get_edid(&p->be, connector);
	drm_edid_connector_update(connector, drm_edid);
	count = drm_edid_connector_add_modes(connector);
	drm_edid_free(drm_edid);

	return count;
}

static int p3s_connector_detect_ctx(struct drm_connector *connector,
				    struct drm_modeset_acquire_ctx *ctx,
				    bool force)
{
	struct p3s_pipe *p = container_of(connector, struct p3s_pipe,
					  connector);

	return p->be.ops->detect(&p->be);
}

static const struct drm_connector_helper_funcs p3s_connector_helper_funcs = {
	.get_modes	= p3s_connector_get_modes,
	.detect_ctx	= p3s_connector_detect_ctx,
};

static const struct drm_connector_funcs p3s_connector_funcs = {
	.fill_modes		= drm_helper_probe_single_connector_modes,
	.destroy		= drm_connector_cleanup,
	.reset			= drm_atomic_helper_connector_reset,
	.atomic_duplicate_state	= drm_atomic_helper_connector_duplicate_state,
	.atomic_destroy_state	= drm_atomic_helper_connector_destroy_state,
};

/* Device */

static const struct drm_mode_config_funcs p3s_mode_config_funcs = {
	.fb_create	= drm_gem_fb_create_with_dirty,
	.atomic_check	= drm_atomic_helper_check,
	.atomic_commit	= drm_atomic_helper_commit,
};

DEFINE_DRM_GEM_FOPS(p3s_fops);

/* No DRIVER_RENDER: there is no GPU here, rendering happens elsewhere. */
static const struct drm_driver p3s_drm_driver = {
	.driver_features	= DRIVER_GEM | DRIVER_MODESET | DRIVER_ATOMIC,
	.fops			= &p3s_fops,
	DRM_GEM_SHMEM_DRIVER_OPS,
	DRM_FBDEV_SHMEM_DRIVER_OPS,
	.name			= P3S_NAME,
	.desc			= "p3s external DisplayPort",
	.major			= 0,
	.minor			= 1,
};

#if IS_ENABLED(CONFIG_DRM_GEM_DMA_HELPER)
DEFINE_DRM_GEM_DMA_FOPS(p3s_dma_fops);

/* panel=1: the same driver with contiguous (CMA) GEM buffers */
static const struct drm_driver p3s_dma_drm_driver = {
	.driver_features	= DRIVER_GEM | DRIVER_MODESET | DRIVER_ATOMIC,
	.fops			= &p3s_dma_fops,
	DRM_GEM_DMA_DRIVER_OPS,
	DRM_FBDEV_DMA_DRIVER_OPS,
	.name			= P3S_NAME,
	.desc			= "p3s external DisplayPort",
	.major			= 0,
	.minor			= 1,
};
#endif

/* Primary plane and CRTC: all CRTCs exist before drm_vblank_init(). */
static int p3s_pipe_crtc_init(struct p3s_pipe *p)
{
	static const u32 formats[] = { DRM_FORMAT_XRGB8888 };
	static const u64 modifiers[] = {
		DRM_FORMAT_MOD_LINEAR,
		DRM_FORMAT_MOD_INVALID
	};
	struct drm_device *drm = p->drm;
	int ret;

	ret = drm_universal_plane_init(drm, &p->plane, 0, &p3s_plane_funcs,
				       formats, ARRAY_SIZE(formats), modifiers,
				       DRM_PLANE_TYPE_PRIMARY, NULL);
	if (ret)
		return ret;
	drm_plane_helper_add(&p->plane, &p3s_plane_helper_funcs);
	drm_plane_enable_fb_damage_clips(&p->plane);

	ret = drm_crtc_init_with_planes(drm, &p->crtc, &p->plane, NULL,
					&p3s_crtc_funcs, NULL);
	if (ret)
		return ret;
	drm_crtc_helper_add(&p->crtc, &p3s_crtc_helper_funcs);

	return 0;
}

static int p3s_pipe_output_init(struct p3s_pipe *p, int encoder_type,
				int connector_type)
{
	struct drm_device *drm = p->drm;
	int ret;

	ret = drm_encoder_init(drm, &p->encoder, &p3s_encoder_funcs,
			       encoder_type, NULL);
	if (ret)
		return ret;
	p->encoder.possible_crtcs = drm_crtc_mask(&p->crtc);

	ret = drm_connector_init(drm, &p->connector, &p3s_connector_funcs,
				 connector_type);
	if (ret)
		return ret;
	drm_connector_helper_add(&p->connector, &p3s_connector_helper_funcs);
	p->connector.polled = DRM_CONNECTOR_POLL_CONNECT |
			      DRM_CONNECTOR_POLL_DISCONNECT;

	return drm_connector_attach_encoder(&p->connector, &p->encoder);
}

static int p3s_modeset_init(struct p3s_dpkms *p)
{
	struct drm_device *drm = &p->drm;
	struct p3s_pipe *dp = &p->dp;
	int ret;

	ret = drmm_mode_config_init(drm);
	if (ret)
		return ret;

	drm->mode_config.max_width = max_t(unsigned int, dp->so.width,
					   DRM_SHADOW_PLANE_MAX_WIDTH);
	drm->mode_config.max_height = max_t(unsigned int, dp->so.height,
					    DRM_SHADOW_PLANE_MAX_HEIGHT);
	drm->mode_config.preferred_depth = 24;
	drm->mode_config.funcs = &p3s_mode_config_funcs;

	ret = p3s_pipe_crtc_init(dp);
	if (ret)
		return ret;

	/*
	 * Before drm_mode_config_reset(), which marks vblank as off. It covers
	 * every CRTC: one that is never turned on by p3s_vblank_on() stays off,
	 * and its events are sent at once.
	 */
	if (dp->be.vblank && dp->be.ops->has_vblank) {
		ret = drm_vblank_init(drm, drm->mode_config.num_crtc);
		if (ret)
			return ret;
	}

	ret = p3s_pipe_output_init(dp, DRM_MODE_ENCODER_TMDS,
				   DRM_MODE_CONNECTOR_DisplayPort);
	if (ret)
		return ret;

	drm_mode_config_reset(drm);

	return 0;
}

static void p3s_backend_fini(struct p3s_pipe *p)
{
	if (p->be.ops->fini)
		p->be.ops->fini(&p->be);
}

static const struct p3s_backend_ops *p3s_find_ops(void)
{
	if (!strcmp(backend, p3s_dummy_ops.name))
		return &p3s_dummy_ops;
	if (!strcmp(backend, p3s_decon2_ops.name))
		return &p3s_decon2_ops;

	return NULL;
}

/* The DP pipe's backend and scanout buffer; p3s_backend_fini() undoes it. */
static int p3s_dp_backend_init(struct p3s_dpkms *p, struct device *dev,
			       const struct p3s_backend_ops *ops)
{
	struct p3s_pipe *dp = &p->dp;
	int ret;

	dp->drm = &p->drm;
	dp->be.ops = ops;
	dp->be.dev = dev;
	dp->be.vblank = vblank;
	INIT_DELAYED_WORK(&dp->retry, p3s_retry_work);
	ret = drmm_mutex_init(&p->drm, &dp->lock);
	if (ret)
		return ret;

	ret = ops->init(&dp->be);
	if (ret)
		return ret;

	ret = ops->scanout_map(&dp->be, &dp->so);
	if (ret)
		goto err_backend;
	if (!dp->so.vaddr || dp->so.pitch < dp->so.width * 4 ||
	    dp->so.size < (size_t)dp->so.pitch * dp->so.height) {
		drm_err(&p->drm, "bad scanout buffer\n");
		ret = -EINVAL;
		goto err_backend;
	}

	return 0;

err_backend:
	p3s_backend_fini(dp);
	return ret;
}

static int p3s_probe(struct platform_device *pdev)
{
	const struct p3s_backend_ops *ops = p3s_find_ops();
	struct p3s_pipe *dp;
	struct p3s_dpkms *p;
	int ret;

	if (!ops)
		return dev_err_probe(&pdev->dev, -EINVAL,
				     "unknown backend \"%s\"\n", backend);

	p = devm_drm_dev_alloc(&pdev->dev, &p3s_drm_driver, struct p3s_dpkms,
			       drm);
	if (IS_ERR(p))
		return PTR_ERR(p);
	platform_set_drvdata(pdev, p);
	dp = &p->dp;

	ret = p3s_dp_backend_init(p, &pdev->dev, ops);
	if (ret)
		return ret;

	ret = p3s_modeset_init(p);
	if (ret)
		goto err_backend;

	drm_kms_helper_poll_init(&p->drm);

	ret = drm_dev_register(&p->drm, 0);
	if (ret)
		goto err_poll;

	if (fbdev)
		drm_client_setup(&p->drm, NULL);

	drm_info(&p->drm, "%s backend, %ux%u scanout\n", ops->name,
		 dp->so.width, dp->so.height);

	return 0;

err_poll:
	drm_kms_helper_poll_fini(&p->drm);
err_backend:
	p3s_backend_fini(dp);
	return ret;
}

static void p3s_remove(struct platform_device *pdev)
{
	struct p3s_dpkms *p = platform_get_drvdata(pdev);
	struct p3s_pipe *dp = &p->dp;

	drm_kms_helper_poll_fini(&p->drm);
	drm_dev_unplug(&p->drm);
	drm_atomic_helper_shutdown(&p->drm);
	/* atomic_disable did this, unless the shutdown commit failed */
	cancel_delayed_work_sync(&dp->retry);
	p3s_backend_fini(dp);
}

static void p3s_shutdown(struct platform_device *pdev)
{
	struct p3s_dpkms *p = platform_get_drvdata(pdev);

	if (p)
		drm_atomic_helper_shutdown(&p->drm);
}

static struct platform_driver p3s_platform_driver = {
	.driver = {
		.name		= P3S_NAME,
		.probe_type	= PROBE_FORCE_SYNCHRONOUS,
	},
	.probe		= p3s_probe,
	.remove		= p3s_remove,
	.shutdown	= p3s_shutdown,
};

/* panel=1: the driver binds to the display node */

#if IS_ENABLED(CONFIG_DRM_GEM_DMA_HELPER)
/* Both CRTCs exist before drm_vblank_init(); the panel's is the first. */
static int p3s_panel_modeset_init(struct p3s_dpkms *p)
{
	struct drm_device *drm = &p->drm;
	struct p3s_pipe *dp = &p->dp;
	int ret;

	ret = drmm_mode_config_init(drm);
	if (ret)
		return ret;

	drm->mode_config.max_width = max_t(unsigned int, dp->so.width,
					   DRM_SHADOW_PLANE_MAX_WIDTH);
	drm->mode_config.max_height = max3(dp->so.height,
					   (unsigned int)P3S_PANEL_HEIGHT,
					   (unsigned int)DRM_SHADOW_PLANE_MAX_HEIGHT);
	drm->mode_config.preferred_depth = 24;
	drm->mode_config.funcs = &p3s_mode_config_funcs;
	drm->mode_config.helper_private = &p3s_panel_mode_config_helpers;

	ret = p3s_panel_crtc_init(&p->lcd, drm);
	if (ret)
		return ret;
	ret = p3s_pipe_crtc_init(dp);
	if (ret)
		return ret;

	ret = drm_vblank_init(drm, drm->mode_config.num_crtc);
	if (ret)
		return ret;

	ret = p3s_pipe_output_init(dp, DRM_MODE_ENCODER_TMDS,
				   DRM_MODE_CONNECTOR_DisplayPort);
	if (ret)
		return ret;

	/*
	 * The last thing that removes simpledrm. Its connector must be gone
	 * before ours is made, or the panel's is not DSI-1.
	 */
	ret = p3s_panel_takeover(&p->lcd, drm);
	if (ret)
		return ret;
	ret = p3s_panel_output_init(&p->lcd, drm);
	if (ret)
		return ret;

	drm_mode_config_reset(drm);

	return 0;
}

static bool p3s_panel_bound;

static int p3s_panel_probe(struct platform_device *pdev)
{
	const struct p3s_backend_ops *ops = p3s_find_ops();
	struct p3s_dpkms *p;
	int ret;

	if (!ops)
		return dev_err_probe(&pdev->dev, -EINVAL,
				     "unknown backend \"%s\"\n", backend);

	p = devm_drm_dev_alloc(&pdev->dev, &p3s_dma_drm_driver,
			       struct p3s_dpkms, drm);
	if (IS_ERR(p))
		return PTR_ERR(p);
	platform_set_drvdata(pdev, p);

	ret = p3s_panel_hw_init(&p->lcd, pdev);
	if (ret)
		return ret;
	if (panel_dry) {
		dev_info(&pdev->dev, "panel_dry: clocks and domains held, simpledrm untouched\n");
		p3s_panel_bound = true;
		return 0;
	}

	ret = p3s_dp_backend_init(p, &pdev->dev, ops);
	if (ret)
		return ret;

	ret = p3s_panel_modeset_init(p);
	if (ret)
		goto err_backend;

	drm_kms_helper_poll_init(&p->drm);

	ret = drm_dev_register(&p->drm, 0);
	if (ret)
		goto err_poll;
	p->registered = true;
	p3s_panel_bound = true;

	if (fbdev)
		drm_client_setup(&p->drm, NULL);

	drm_info(&p->drm, "panel and %s backend, %ux%u scanout, DMA GEM\n",
		 ops->name, p->dp.so.width, p->dp.so.height);

	return 0;

err_poll:
	drm_kms_helper_poll_fini(&p->drm);
err_backend:
	p3s_backend_fini(&p->dp);
	if (p->lcd.taken)
		drm_err(&p->drm, "probe failed after the takeover: %d; no console until an insmod succeeds or a reboot\n",
			ret);
	return ret;
}

static void p3s_panel_platform_remove(struct platform_device *pdev)
{
	struct p3s_dpkms *p = platform_get_drvdata(pdev);

	/* panel_dry: devres releases everything */
	if (!p->registered)
		return;
	drm_kms_helper_poll_fini(&p->drm);
	drm_dev_unplug(&p->drm);
	drm_atomic_helper_shutdown(&p->drm);
	cancel_delayed_work_sync(&p->dp.retry);
	p3s_panel_remove(&p->lcd);
	p3s_backend_fini(&p->dp);
}

static void p3s_panel_shutdown(struct platform_device *pdev)
{
	struct p3s_dpkms *p = platform_get_drvdata(pdev);

	if (p && p->registered)
		drm_atomic_helper_shutdown(&p->drm);
}

/* No MODULE_DEVICE_TABLE(): the node must not autoload the module. */
static const struct of_device_id p3s_panel_of_match[] = {
	{ .compatible = "samsung,exynos2100-p3s-display" },
	{ }
};

static struct platform_driver p3s_panel_driver = {
	.driver = {
		.name			= P3S_NAME,
		.of_match_table		= p3s_panel_of_match,
		.probe_type		= PROBE_FORCE_SYNCHRONOUS,
		.suppress_bind_attrs	= true,
	},
	.probe		= p3s_panel_probe,
	.remove		= p3s_panel_platform_remove,
	.shutdown	= p3s_panel_shutdown,
};

static int __init p3s_panel_register(void)
{
	int ret;

	ret = platform_driver_register(&p3s_panel_driver);
	if (ret)
		return ret;
	/* no node, or a failed probe: fail insmod */
	if (!p3s_panel_bound) {
		platform_driver_unregister(&p3s_panel_driver);
		return -ENODEV;
	}

	return 0;
}

static void p3s_panel_unregister(void)
{
	platform_driver_unregister(&p3s_panel_driver);
}
#else
static int p3s_panel_register(void)
{
	pr_err(P3S_NAME ": panel=1 needs a kernel with CONFIG_DRM_GEM_DMA_HELPER, this module was built without it\n");
	return -EOPNOTSUPP;
}

static void p3s_panel_unregister(void)
{
}
#endif

static struct platform_device *p3s_pdev;

static int __init p3s_dpkms_init(void)
{
	int ret;

	if (panel_dry && !panel) {
		pr_err(P3S_NAME ": panel_dry needs panel=1\n");
		return -EINVAL;
	}
	if (panel)
		return p3s_panel_register();

	ret = platform_driver_register(&p3s_platform_driver);
	if (ret)
		return ret;

	p3s_pdev = platform_device_register_simple(P3S_NAME,
						   PLATFORM_DEVID_NONE,
						   NULL, 0);
	if (IS_ERR(p3s_pdev)) {
		ret = PTR_ERR(p3s_pdev);
		goto err_driver;
	}

	/* A failed probe does not fail the registration: fail insmod here. */
	if (!device_is_bound(&p3s_pdev->dev)) {
		ret = -ENODEV;
		goto err_device;
	}

	return 0;

err_device:
	platform_device_unregister(p3s_pdev);
err_driver:
	platform_driver_unregister(&p3s_platform_driver);
	return ret;
}

static void __exit p3s_dpkms_exit(void)
{
	if (panel) {
		p3s_panel_unregister();
		return;
	}
	platform_device_unregister(p3s_pdev);
	platform_driver_unregister(&p3s_platform_driver);
}

module_init(p3s_dpkms_init);
module_exit(p3s_dpkms_exit);

MODULE_DESCRIPTION("p3s Exynos 2100 external DisplayPort KMS driver");
MODULE_LICENSE("GPL");
