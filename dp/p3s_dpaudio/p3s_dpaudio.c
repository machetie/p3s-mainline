// SPDX-License-Identifier: GPL-2.0-only
/*
 * Sound through the USB-C DisplayPort monitor of the p3s: an ALSA card that
 * feeds the Exynos 2100 DP controller's audio FIFO with PDMA0 (a PL330) on
 * request 28, as the vendor's sound/soc/samsung/dp_dma.c does. No ABOX.
 * Modelled on pulpoff/linux-beyond0lte s10e_dp_audio.c (GPL-2.0-only).
 *
 * The audio registers belong to p3s_dp. 48 kHz, 2 channels, S16_LE only.
 *
 * The DT node "p3s,dp-audio" holds PDMA0 as a child that nothing populates at
 * boot: the controller is first touched when this module loads.
 *
 *   bist=1   no card and no DMA: the DP controller's own tone until rmmod
 */
#include <linux/dma-mapping.h>
#include <linux/dmaengine.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <linux/workqueue.h>
#include <sound/core.h>
#include <sound/initval.h>
#include <sound/jack.h>
#include <sound/pcm.h>
#include <sound/pcm_params.h>

#include "p3s_dp.h"

#define JACK_POLL_MS	1000

static bool bist;
module_param(bist, bool, 0444);
MODULE_PARM_DESC(bist, "play the DP controller's own tone; needs no DT node");

struct dpaudio {
	struct snd_card *card;
	struct snd_jack *jack;
	struct dma_chan *chan;
	dma_cookie_t cookie;
	struct delayed_work poll;
	bool jack_in;
};

/* The open stream, for p3s_dp's "video is going away" callback. */
static DEFINE_MUTEX(stream_lock);
static struct snd_pcm_substream *stream;

static void lost_work_fn(struct work_struct *work)
{
	guard(mutex)(&stream_lock);
	if (stream)
		snd_pcm_stop_xrun(stream);
}

static DECLARE_WORK(lost_work, lost_work_fn);

/* under p3s_dp's lock */
static void dpaudio_lost(void)
{
	schedule_work(&lost_work);
}

/* What the sink advertises: the CEA short audio descriptors. Only logged. */
static void log_sink_audio(struct device *dev)
{
	u8 edid[512];
	int len = p3s_dp_audio_edid(edid, sizeof(edid));
	bool found = false;
	int b, i, k;

	for (b = 128; b + 128 <= len; b += 128) {
		const u8 *x = edid + b;

		if (x[0] != 0x02 || x[1] < 3 || x[2] > 127)
			continue;
		for (i = 4; i < x[2]; i += 1 + (x[i] & 31)) {
			if (x[i] >> 5 != 1)	/* audio data block */
				continue;
			for (k = i + 1; k + 2 < i + 1 + (x[i] & 31) && k + 2 < 127; k += 3) {
				dev_info(dev, "sink audio: format %u, %u channels, rates %02x, sizes %02x\n",
					 (x[k] >> 3) & 15, (x[k] & 7) + 1,
					 x[k + 1], x[k + 2]);
				found = true;
			}
		}
	}
	if (!found)
		dev_info(dev, "sink audio: no descriptor in %d bytes of EDID\n", len);
}

static const struct snd_pcm_hardware dpaudio_hw = {
	.info = SNDRV_PCM_INFO_INTERLEAVED | SNDRV_PCM_INFO_BLOCK_TRANSFER |
		SNDRV_PCM_INFO_MMAP | SNDRV_PCM_INFO_MMAP_VALID,
	.formats = SNDRV_PCM_FMTBIT_S16_LE,
	.rates = SNDRV_PCM_RATE_48000,
	.rate_min = 48000,
	.rate_max = 48000,
	.channels_min = 2,
	.channels_max = 2,
	.buffer_bytes_max = 256 * 1024,
	.period_bytes_min = 256,
	.period_bytes_max = 64 * 1024,
	.periods_min = 2,
	.periods_max = 128,
	.fifo_size = 32,
};

static int dpaudio_open(struct snd_pcm_substream *ss)
{
	int ret;

	ss->runtime->hw = dpaudio_hw;
	ret = snd_pcm_hw_constraint_integer(ss->runtime, SNDRV_PCM_HW_PARAM_PERIODS);
	if (ret < 0)
		return ret;
	guard(mutex)(&stream_lock);
	stream = ss;
	return 0;
}

static int dpaudio_close(struct snd_pcm_substream *ss)
{
	guard(mutex)(&stream_lock);
	stream = NULL;
	return 0;
}

static int dpaudio_hw_params(struct snd_pcm_substream *ss,
			     struct snd_pcm_hw_params *params)
{
	struct dpaudio *a = snd_pcm_substream_chip(ss);
	/* one word, two samples, per request */
	struct dma_slave_config cfg = {
		.direction = DMA_MEM_TO_DEV,
		.dst_addr = P3S_DP_AUDIO_FIFO,
		.dst_addr_width = DMA_SLAVE_BUSWIDTH_4_BYTES,
		.dst_maxburst = 1,
	};

	return dmaengine_slave_config(a->chan, &cfg);
}

static int dpaudio_prepare(struct snd_pcm_substream *ss)
{
	struct dpaudio *a = snd_pcm_substream_chip(ss);
	int ret = p3s_dp_audio_prepare(false);

	/*
	 * Without video, succeed so that the card can be probed with no
	 * monitor; the start trigger then fails.
	 */
	if (ret == -ENODEV)
		return 0;
	if (!ret)
		log_sink_audio(a->card->dev);
	return ret;
}

static void dpaudio_period(void *data)
{
	snd_pcm_period_elapsed(data);
}

static int dpaudio_trigger(struct snd_pcm_substream *ss, int cmd)
{
	struct dpaudio *a = snd_pcm_substream_chip(ss);
	struct dma_async_tx_descriptor *desc;
	int ret;

	switch (cmd) {
	case SNDRV_PCM_TRIGGER_START:
		desc = dmaengine_prep_dma_cyclic(a->chan, ss->runtime->dma_addr,
						 snd_pcm_lib_buffer_bytes(ss),
						 snd_pcm_lib_period_bytes(ss),
						 DMA_MEM_TO_DEV,
						 DMA_PREP_INTERRUPT);
		if (!desc)
			return -ENOMEM;
		desc->callback = dpaudio_period;
		desc->callback_param = ss;
		a->cookie = dmaengine_submit(desc);
		ret = dma_submit_error(a->cookie);
		if (ret)
			return ret;
		dma_async_issue_pending(a->chan);
		ret = p3s_dp_audio_trigger(true);
		if (ret)
			dmaengine_terminate_async(a->chan);
		return ret;
	case SNDRV_PCM_TRIGGER_STOP:
		p3s_dp_audio_trigger(false);
		dmaengine_terminate_async(a->chan);
		return 0;
	}
	return -EINVAL;
}

static int dpaudio_sync_stop(struct snd_pcm_substream *ss)
{
	struct dpaudio *a = snd_pcm_substream_chip(ss);

	dmaengine_synchronize(a->chan);
	return 0;
}

static int dpaudio_hw_free(struct snd_pcm_substream *ss)
{
	dpaudio_sync_stop(ss);
	p3s_dp_audio_off();
	return 0;
}

static snd_pcm_uframes_t dpaudio_pointer(struct snd_pcm_substream *ss)
{
	struct dpaudio *a = snd_pcm_substream_chip(ss);
	size_t size = snd_pcm_lib_buffer_bytes(ss);
	struct dma_tx_state state;
	size_t pos = 0;

	dmaengine_tx_status(a->chan, a->cookie, &state);
	if (state.residue > 0 && state.residue <= size)
		pos = size - state.residue;
	return bytes_to_frames(ss->runtime, pos);
}

static const struct snd_pcm_ops dpaudio_ops = {
	.open = dpaudio_open,
	.close = dpaudio_close,
	.hw_params = dpaudio_hw_params,
	.hw_free = dpaudio_hw_free,
	.prepare = dpaudio_prepare,
	.trigger = dpaudio_trigger,
	.sync_stop = dpaudio_sync_stop,
	.pointer = dpaudio_pointer,
};

/* The jack is in while a video stream runs. */
static void dpaudio_poll(struct work_struct *work)
{
	struct dpaudio *a = container_of(work, struct dpaudio, poll.work);
	bool in = p3s_dp_audio_ready();

	if (in != a->jack_in) {
		a->jack_in = in;
		snd_jack_report(a->jack, in ? SND_JACK_AVOUT : 0);
		dev_info(a->card->dev, "jack %s\n", in ? "in" : "out");
	}
	queue_delayed_work(system_freezable_wq, &a->poll,
			   msecs_to_jiffies(JACK_POLL_MS));
}

static void dpaudio_depopulate(void *dev)
{
	of_platform_depopulate(dev);
}

static void dpaudio_release_chan(void *chan)
{
	dma_release_channel(chan);
}

static int dpaudio_probe(struct platform_device *pdev)
{
	struct device *dev = &pdev->dev;
	struct snd_pcm *pcm;
	struct dpaudio *a;
	struct snd_card *card;
	int ret;

	/* creates PDMA0; the built-in pl330 driver binds here */
	ret = of_platform_populate(dev->of_node, NULL, NULL, dev);
	if (ret)
		return dev_err_probe(dev, ret, "PDMA0 node\n");
	ret = devm_add_action_or_reset(dev, dpaudio_depopulate, dev);
	if (ret)
		return ret;

	ret = snd_devm_card_new(dev, SNDRV_DEFAULT_IDX1, "P3SDP", THIS_MODULE,
				sizeof(*a), &card);
	if (ret)
		return ret;
	a = card->private_data;
	a->card = card;
	strscpy(card->driver, "p3s-dpaudio");
	strscpy(card->shortname, "P3SDP");
	strscpy(card->longname, "p3s DisplayPort audio");

	a->chan = dma_request_chan(dev, "tx");
	if (IS_ERR(a->chan)) {
		ret = PTR_ERR(a->chan);
		/* no deferral: each retry would add and remove PDMA0 again */
		if (ret == -EPROBE_DEFER)
			ret = -ENODEV;
		return dev_err_probe(dev, ret, "DMA channel (did pl330 bind?)\n");
	}
	ret = devm_add_action_or_reset(dev, dpaudio_release_chan, a->chan);
	if (ret)
		return ret;

	ret = snd_pcm_new(card, "DisplayPort", 0, 1, 0, &pcm);
	if (ret)
		return ret;
	pcm->private_data = a;
	strscpy(pcm->name, "DisplayPort");
	snd_pcm_set_ops(pcm, SNDRV_PCM_STREAM_PLAYBACK, &dpaudio_ops);
	snd_pcm_set_managed_buffer_all(pcm, SNDRV_DMA_TYPE_DEV,
				       a->chan->device->dev,
				       64 * 1024, 256 * 1024);

	ret = snd_jack_new(card, "HDMI/DP", SND_JACK_AVOUT, &a->jack, true,
			   false);
	if (ret)
		return ret;
	ret = snd_card_register(card);
	if (ret)
		return ret;

	platform_set_drvdata(pdev, a);
	p3s_dp_audio_set_lost(dpaudio_lost);
	INIT_DELAYED_WORK(&a->poll, dpaudio_poll);
	queue_delayed_work(system_freezable_wq, &a->poll, 0);
	dev_info(dev, "card P3SDP, DMA %s\n", dma_chan_name(a->chan));
	return 0;
}

static void dpaudio_remove(struct platform_device *pdev)
{
	struct dpaudio *a = platform_get_drvdata(pdev);

	cancel_delayed_work_sync(&a->poll);
	/* stops the stream and waits for the files to close */
	snd_card_disconnect_sync(a->card);
	p3s_dp_audio_set_lost(NULL);
	cancel_work_sync(&lost_work);
	p3s_dp_audio_off();
}

static const struct of_device_id dpaudio_of_match[] = {
	{ .compatible = "p3s,dp-audio" },
	{ }
};
MODULE_DEVICE_TABLE(of, dpaudio_of_match);

static struct platform_driver dpaudio_driver = {
	.probe = dpaudio_probe,
	.remove = dpaudio_remove,
	.driver = {
		.name = "p3s-dpaudio",
		.of_match_table = dpaudio_of_match,
		/* sysfs unbind would take PDMA0 with it */
		.suppress_bind_attrs = true,
	},
};

static int __init dpaudio_init(void)
{
	int ret;

	if (bist) {
		ret = p3s_dp_audio_prepare(true);
		if (ret)
			pr_err("p3s_dpaudio: tone: %d (is video running?)\n", ret);
		return ret;
	}
	return platform_driver_register(&dpaudio_driver);
}
module_init(dpaudio_init);

static void __exit dpaudio_exit(void)
{
	if (bist)
		p3s_dp_audio_off();
	else
		platform_driver_unregister(&dpaudio_driver);
}
module_exit(dpaudio_exit);

MODULE_DESCRIPTION("p3s DisplayPort audio over PL330");
MODULE_LICENSE("GPL");
