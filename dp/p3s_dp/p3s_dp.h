/* SPDX-License-Identifier: GPL-2.0 */
/*
 * In-kernel interface of p3s_dp.ko, used by p3s_dpkms.ko. All functions sleep
 * and serialise against the debugfs commands on the same lock.
 */
#ifndef P3S_DP_H
#define P3S_DP_H

#include <linux/types.h>

#define P3S_DP_FMT_XRGB8888	4	/* DPP format code */
#define P3S_DP_KHZ		148500	/* the only timing: 1920x1080p60 */

/* A linear buffer the display DMA reads by physical address. */
struct p3s_dp_fb {
	u32 base;		/* 16-byte aligned, at or above 0x80000000 */
	u32 width, height;	/* pixels; centred in 1920x1080 */
	u32 stride_px;
	u32 fmt;		/* P3S_DP_FMT_XRGB8888 */
};

/*
 * Type-C state from the max77705 driver: orientation (1 normal, 2 reverse,
 * 0 none) and whether DisplayPort alt mode was entered (state file
 * "altmode 7") or the phone is power source and data host, where the MAX77705
 * may have entered it unseen. Touches no hardware. A USB device passes the
 * second test too: p3s_dp_sink_probe() tells them apart.
 */
int p3s_dp_sink_state(int *orient, bool *dp_mode);

/*
 * Does a DisplayPort sink answer a DPCD_REV read? Call with the orientation
 * when p3s_dp_sink_state() reports a candidate, and with a value <= 0 when it
 * does not, to forget the result. Brings up AUX if needed. No AUX traffic
 * during scanout or within 5 s of the last probe: the cached result is
 * returned. Two failures in a row mean gone; after six, no more probes until
 * the next Type-C event.
 */
bool p3s_dp_sink_probe(int orient);

/* Bring up AUX if needed and copy the EDID. Returns its length in bytes. */
int p3s_dp_get_edid(int orient, u8 *buf, size_t len);

/*
 * AUX bring-up and link training. Keeps a link that is still good. On error
 * everything is restored.
 */
int p3s_dp_link_up(int orient);

/* Start DECON2 on @fb. Needs p3s_dp_link_up(). */
int p3s_dp_scanout_start(const struct p3s_dp_fb *fb);

/*
 * Stop DECON2 and the stream; the link stays trained. On an error DECON2 is
 * still running and the buffer must not be freed or reused.
 */
int p3s_dp_scanout_stop(void);

/* Stop everything and undo every change. Same error rule as scanout_stop. */
int p3s_dp_restore(void);

/*
 * SST1 audio, for p3s_dpaudio.ko: 48 kHz, 2 channels, S16_LE, into the FIFO at
 * P3S_DP_AUDIO_FIFO by DMA. Nothing touches the audio registers until
 * p3s_dp_audio_prepare().
 */
#define P3S_DP_AUDIO_FIFO	0x10ab5818

/* A video stream is running on a trained link. */
bool p3s_dp_audio_ready(void);

/*
 * Program the audio registers; @sine plays the controller's own test tone.
 * -ENODEV without a video stream.
 */
int p3s_dp_audio_prepare(bool sine);

/* Start or stop the DMA requests. Atomic; -ENODEV if the audio is gone. */
int p3s_dp_audio_trigger(bool on);

/* Undo p3s_dp_audio_prepare(). */
void p3s_dp_audio_off(void);

/*
 * @lost is called, with p3s_dp's lock held, when p3s_dp stops the video under
 * the audio: it must not call back into p3s_dp. NULL to unregister.
 */
void p3s_dp_audio_set_lost(void (*lost)(void));

/* The last EDID read, without AUX traffic. Returns its length. */
int p3s_dp_audio_edid(u8 *buf, size_t len);

#endif
