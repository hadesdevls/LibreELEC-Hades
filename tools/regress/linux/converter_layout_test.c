// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The sound of a Tiger Lake DisplayPort port through a converter to HDMI (linux-9845). The included
 * functions come from the patched kernel, of i915 and of the HDMI codec driver. What is modelled is
 * the display around them, as the reports of issues 56 and 76 and the work on a Core i5-11320H
 * describe it: a port that sends stereo in one layout and more channels in another, that stops for
 * good when the layout changes while it sends, and that starts again only when the display and the
 * audio part are without power at the same time.
 */
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t u32;
typedef uint16_t hda_nid_t;

enum transcoder { TRANSCODER_A };
enum { POWER_DOMAIN_AUDIO_PLAYBACK };
enum { AC_FMT_CHAN_MASK = 15, AC_VERB_GET_STREAM_FORMAT = 0xa00 };
enum { SILENT_STREAM_KAE = 2 };
enum { DP_DS_PORT_TYPE_MASK = 7, DP_DS_PORT_TYPE_VGA = 1, DP_DS_PORT_TYPE_HDMI = 3 };
enum { REG_STATUS = 1, REG_VLD, REG_CFG };
#define TGL_AUD_BACKEND_STATUS REG_STATUS
#define TGL_AUD_BACKEND_STOPPED 0x00924924
#define HSW_AUD_PIN_ELD_CP_VLD REG_VLD
#define HSW_AUD_CFG(t) (REG_CFG + (t))
#define AUDIO_OUTPUT_ENABLE(t) (1u << (2 + 4 * (t)))
#define AUD_CONFIG_N_VALUE_INDEX (1u << 29)
#define TGL 0x80862812
#define ADLP 0x8086281c

struct device { int id; };
struct ww { int dummy; };
struct intel_crtc_state { enum transcoder cpu_transcoder; bool dp; };
struct drm_crtc { int id; };
struct intel_crtc { struct drm_crtc base; struct intel_crtc_state *config; };
struct intel_dp { unsigned char dpcd[16], downstream_ports[4]; bool hdmi_sink; };
struct intel_encoder { struct { struct drm_crtc *crtc; } base; struct intel_dp *dp; };
struct intel_audio_state { struct intel_encoder *encoder; };
struct mutex { bool held; };
struct intel_display {
	void *drm;
	struct { bool tigerlake; } platform;
	struct { void *modeset_state; } restore;
	struct {
		struct mutex mutex;
		int power_refcount;
		struct { bool used, stays; unsigned long restarted; } converter;
	} audio;
};
struct hdac_device { unsigned int vendor_id; };
struct hdmi_pcm { bool prepare_failed; };
struct hdmi_spec_per_pin {
	struct hdmi_pcm *pcm;
	struct mutex lock;
	int channels;
	bool setup, non_pcm, silent_stream;
};
struct hda_codec;
struct hdmi_spec {
	unsigned long pcm_in_use;
	int silent_stream_type;
	struct hdmi_spec_per_pin pin;
	struct { int (*pin_hbr_setup)(struct hda_codec *, hda_nid_t, int, bool); } ops;
};
struct hda_codec { struct hdmi_spec *spec; struct hdac_device core; };

/* The display */
static struct {
	unsigned long now;		/* ms */
	bool lit, sending, stopped, stuck_for_ever, other_power, no_state;
	bool codec_awake, index, reads_fail;
	unsigned int format, tag, seen_layout;
	unsigned long output_off, dark;	/* since when; dark: display and audio part without power */
	unsigned int reads, holds, lets, restarts, waited, early, blind, codec_refs, said;
	unsigned long transient;	/* until when a passing state shows */
	bool pcm_lock;
} hw;
static struct intel_display dev;
static struct intel_crtc_state config = { TRANSCODER_A, true };
static struct intel_crtc crtc = { { 1 }, &config };
static struct intel_dp dp;
static struct intel_encoder port;
static struct intel_audio_state audio_state;
static struct hdmi_spec spec;
static struct hda_codec codec = { .spec = &spec };
static bool converter_layout_hold;

static unsigned int layout(unsigned int format)
{
	return (format & AC_FMT_CHAN_MASK) > 1;
}

static void power_changes(void)
{
	bool dark = !hw.lit && !dev.audio.power_refcount && !hw.other_power;

	if (!dark)
		hw.dark = 0;
	else if (!hw.dark)
		hw.dark = hw.now;
}

static void msleep(unsigned int ms)
{
	hw.now += ms;
	hw.waited += ms;
	if (hw.dark && hw.now - hw.dark >= 300 && !hw.stuck_for_ever)
		hw.stopped = false;
}

/* The layout of what goes out is the one of the converter; a change under a port that sends stops it */
static void look_at_the_layout(void)
{
	if (layout(hw.format) == hw.seen_layout)
		return;
	if (hw.lit && hw.codec_awake && (hw.sending || hw.now - hw.output_off < 42))
		hw.stopped = true;
	hw.seen_layout = layout(hw.format);
}

static bool heard(void)
{
	return hw.lit && hw.codec_awake && hw.sending && hw.index && hw.tag && !hw.stopped;
}

#define jiffies (hw.now)
#define msecs_to_jiffies(ms) (ms)
#define time_before(a, b) ((long)((a) - (b)) < 0)
#define to_intel_display(d) ((void)(d), &dev)
#define to_intel_crtc(c) ((struct intel_crtc *)(c))
#define port_name(p) ((p) + 'A')
#define lockdep_assert_held(m) do { if (!(m)->held) abort(); } while (0)
#define drm_info say
#define drm_warn say
#define intel_crtc_has_dp_encoder(c) ((c)->dp)
#define enc_to_intel_dp(e) ((e)->dp)
#define drm_dp_is_branch(d) ((d)[5] & 1)
#define intel_dp_has_hdmi_sink(d) ((d)->hdmi_sink)
#define READ_ONCE(x) (x)
#define usleep_range(...) ((void)0)
#define guard(kind) guard_##kind
#define guard_mutex(m) ((void)(m))
#define is_hbr_format(f) (((f) & 0x8000) && ((f) & 15) == 7)
#define pin_id_to_pin_index(c, nid, dev_id) 0
#define get_pin(s, i) ((void)(i), &(s)->pin)
#define haswell_verify_D0(...) ((void)0)
#define silent_stream_set_kae(...) ((void)0)
#define intel_pin_hbr_setup pin_hbr
#define hda_codec_dev(c) ((void)(c), &codec_device)
static struct device codec_device, gpu;

static __attribute__((format(printf, 2, 3))) void say(void *drm, const char *format, ...)
{
	hw.said++;
}

static void mutex_lock(struct mutex *m)
{
	if (m->held)
		abort();
	m->held = true;
}

static void mutex_unlock(struct mutex *m)
{
	m->held = false;
}

static struct intel_audio_state *find_audio_state(struct intel_display *display, int p, int pipe)
{
	return p == 3 && pipe == 0 ? &audio_state : NULL;
}

static unsigned long intel_audio_component_get_power(struct device *kdev)
{
	dev.audio.power_refcount++;
	power_changes();
	return 1;
}

static void intel_audio_component_put_power(struct device *kdev, unsigned long cookie)
{
	dev.audio.power_refcount--;
	power_changes();
}

static u32 intel_de_read(struct intel_display *display, int reg)
{
	if (reg != REG_STATUS || !dev.audio.power_refcount)
		abort();
	hw.reads++;
	if (hw.reads_fail)
		return ~0u;
	if (hw.now < hw.transient)
		return 0x00492112;
	return hw.stopped ? 0x00492912 : 0x00492092;
}

static void intel_de_rmw(struct intel_display *display, int reg, u32 clear, u32 set)
{
	if (reg == REG_CFG && clear == AUD_CONFIG_N_VALUE_INDEX && !set) {
		hw.index = false;
		return;
	}
	if (reg != REG_VLD || (clear | set) != AUDIO_OUTPUT_ENABLE(TRANSCODER_A))
		abort();
	if (clear) {
		hw.holds++;
		hw.sending = false;
		hw.output_off = hw.now;
	}
	if (set) {
		hw.lets++;
		/* A frame has to pass with the new layout before it is sent */
		hw.early += hw.now - hw.output_off < 84;
		hw.blind += !hw.index;
		hw.sending = true;
	}
}

static void hsw_audio_config_update(struct intel_encoder *encoder, const struct intel_crtc_state *c)
{
	if (encoder != &port || c != &config)
		abort();
	hw.index = true;
}

/* Both the notice of the ELD and Kodi's frames wait for these locks */
static void intel_display_reset_prepare(struct intel_display *display)
{
	if (display->audio.mutex.held || hw.pcm_lock || spec.pin.lock.held || display->restore.modeset_state)
		abort();
	hw.restarts++;
	if (hw.no_state)
		return;
	display->restore.modeset_state = &hw;
	hw.lit = hw.sending = false;
	power_changes();
}

static void intel_display_reset_finish(struct intel_display *display, bool test_only)
{
	if (!test_only)
		abort();
	if (!display->restore.modeset_state)
		return;
	display->restore.modeset_state = NULL;
	hw.lit = hw.sending = hw.index = true;
	power_changes();
}

#define intel_display_power_flush_work(d) ((void)0)
static bool intel_display_power_is_enabled(struct intel_display *display, int domain)
{
	return !hw.dark;
}

static int pm_runtime_put_sync_suspend(struct device *d)
{
	if (--hw.codec_refs)
		return -EAGAIN;
	hw.codec_awake = false;
	hw.format = hw.tag = 0;
	hw.seen_layout = 0;	/* the codec forgets it and nothing goes out */
	intel_audio_component_put_power(&gpu, 1);
	return 0;
}

static int pm_runtime_get_sync(struct device *d)
{
	if (!hw.codec_refs++ && !hw.codec_awake) {
		intel_audio_component_get_power(&gpu);
		hw.codec_awake = true;
	}
	return 0;
}

static unsigned int snd_hda_codec_read(struct hda_codec *c, int nid, int flags, int verb, int value)
{
	if (nid != 3 || verb != AC_VERB_GET_STREAM_FORMAT)
		abort();
	return hw.format;
}

static int pin_hbr(struct hda_codec *c, hda_nid_t nid, int dev_id, bool hbr)
{
	return 0;
}

static int fail_setup;
static int snd_hda_hdmi_setup_stream(struct hda_codec *c, hda_nid_t cvt, hda_nid_t pin, int dev_id,
				     u32 tag, int format)
{
	if (fail_setup)
		return fail_setup;
	hw.tag = tag;
	hw.format = format;
	look_at_the_layout();
	return 0;
}

static int snd_hdac_acomp_hold_output(struct hdac_device *c, hda_nid_t nid, int dev_id, bool hold);
static bool snd_hdac_acomp_output_stuck(struct hdac_device *c);
static int snd_hdac_acomp_restart_output(struct hdac_device *c);

#include <driver.inc>

static int snd_hdac_acomp_hold_output(struct hdac_device *c, hda_nid_t nid, int dev_id, bool hold)
{
	return intel_audio_component_hold_output(&gpu, nid == 6 ? 3 : 1, dev_id, hold);
}

static bool snd_hdac_acomp_output_stuck(struct hdac_device *c)
{
	return intel_audio_component_output_stuck(&gpu);
}

static int snd_hdac_acomp_restart_output(struct hdac_device *c)
{
	return intel_audio_component_restart_output(&gpu);
}

static unsigned int checks, failures;
static const char *failed[32];
static void check(const char *group, bool passed)
{
	checks++;
	if (passed)
		return;
	for (unsigned int i = 0; i < failures; i++)
		if (!strcmp(failed[i], group))
			return;
	if (failures == 32)
		abort();
	failed[failures++] = group;
	printf("FAIL %s\n", group);
}

/* The PC of issues 56 and 76: a menu in stereo on a port through a converter */
static void reset(void)
{
	static struct hdmi_pcm pcm;

	memset(&hw, 0, sizeof(hw));
	memset(&dev, 0, sizeof(dev));
	memset(&spec, 0, sizeof(spec));
	memset(&dp, 0, sizeof(dp));
	pcm = (struct hdmi_pcm) { 0 };
	dev.platform.tigerlake = true;
	dp.dpcd[5] = 1;
	dp.downstream_ports[0] = 8 | DP_DS_PORT_TYPE_HDMI;
	dp.hdmi_sink = true;
	port.base.crtc = &crtc.base;
	port.dp = &dp;
	audio_state.encoder = &port;
	config.dp = true;
	codec.core.vendor_id = TGL;
	spec.pin.pcm = &pcm;
	spec.ops.pin_hbr_setup = intel_pin_hbr_setup;
	converter_layout_hold = true;
	fail_setup = 0;
	hw.now = 100000;
	hw.lit = hw.sending = hw.index = true;
	pm_runtime_get_sync(&codec_device);
	hw.codec_refs = 0;
}

/* As the sound card does it: the codec awake, then the PCM of the HDMI driver */
static void open_pcm(void)
{
	pm_runtime_get_sync(&codec_device);
	tgl_before_open(&codec);
	hw.pcm_lock = true;
	spec.pcm_in_use |= 2;
	hw.pcm_lock = false;
}

static int prepare(unsigned int format)
{
	static unsigned int tag;

	hw.pcm_lock = true;
	int rc = i915_hsw_setup_stream(&codec, 3, 6, 0, 1 + (++tag & 7), format);
	hw.pcm_lock = false;
	return rc;
}

/* The codec does not sleep yet, and the converter keeps the last format */
static void close_pcm(void)
{
	spec.pcm_in_use &= ~2ul;
	hw.tag = 0;
	hw.codec_refs--;
	msleep(200);
}

static bool plays(unsigned int format)
{
	open_pcm();
	bool sound = !prepare(format) && heard();
	msleep(5000);
	close_pcm();
	return sound;
}

/* What was done on that PC, in its order: 7.1 PCM and TrueHD left it silent until a restart */
static void test_steps(void)
{
	static const struct { const char *what; unsigned int format; } steps[] = {
		{ "menu", 0x0011 }, { "speakers-7.1", 0x0017 }, { "ac3", 0x8011 }, { "eac3", 0x9811 },
		{ "truehd", 0x9817 }, { "stereo", 0x0011 }, { "menu", 0x0011 },
	};

	reset();
	for (unsigned int i = 0; i < 7; i++)
		check(steps[i].what, plays(steps[i].format));
	check("steps", !hw.stopped && !hw.restarts && hw.holds == hw.lets && hw.holds == 4 &&
	      !hw.early && !hw.blind && !dev.audio.mutex.held);

	/* Five channels and one change like any other of the kind, and a stream like the last does not */
	reset();
	check("5.1", plays(0x0015) && hw.holds == 1);
	check("same", plays(0x0015) && hw.holds == 1 && hw.waited == 2 * 5200 + 135);
	check("7.1-after-5.1", plays(0x0017) && hw.holds == 2);

	/* What fails to be set up is let go of all the same */
	reset();
	fail_setup = -EIO;
	open_pcm();
	check("failed-setup", prepare(0x9817) == -EIO && hw.holds == 1 && hw.lets == 1 && hw.index &&
	      hw.sending && spec.pin.pcm->prepare_failed);
}

/* Up to two channels: the same as before, without a wait or a look at anything */
static void test_stereo(void)
{
	static const unsigned int formats[] = { 0x0011, 0x4011, 0x8011, 0x9811, 0x0010, 0x0011 };

	reset();
	for (unsigned int i = 0; i < 6; i++)
		check("stereo", plays(formats[i]));
	check("stereo", !hw.holds && !hw.reads && !hw.restarts && hw.waited == 6 * 5200);
}

/* Any other output, and the option off: nothing is touched */
static void test_others(void)
{
	for (int other = 0; other < 9; other++) {
		reset();
		switch (other) {
		case 0: codec.core.vendor_id = ADLP; break;
		case 1: dev.platform.tigerlake = false; break;
		case 2: dp.dpcd[5] = 0; break;
		case 3: dp.downstream_ports[0] = 8 | DP_DS_PORT_TYPE_VGA; break;
		case 4: dp.hdmi_sink = false; break;
		case 5: config.dp = false; break;
		case 6: audio_state.encoder->base.crtc = NULL; break;
		case 7: crtc.config = NULL; break;
		case 8: converter_layout_hold = false; break;
		}
		plays(0x9817);
		plays(0x0011);
		check("others", !hw.holds && !hw.lets && !hw.reads && !hw.restarts &&
		      hw.waited == 2 * 5200 && !dev.audio.mutex.held && dev.audio.power_refcount == 1);
		port.base.crtc = &crtc.base;
		crtc.config = &config;
	}
}

/* It stopped all the same: the next stream brings it back, whatever its format */
static void test_restart(void)
{
	for (int wide = 0; wide < 2; wide++) {
		reset();
		plays(0x9817);
		hw.stopped = true;
		check("comes-back", plays(wide ? 0x9817 : 0x0011) && hw.restarts == 1 && !hw.stopped &&
		      hw.lit && dev.audio.power_refcount == 1 && hw.codec_awake);
		check("comes-back", plays(0x0011) && hw.restarts == 1);
	}

	/* Another stream runs, the codec or the display is in use, or nothing could be saved */
	reset();
	plays(0x9817);
	hw.stopped = true;
	spec.pcm_in_use = 1;
	plays(0x0011);
	check("in-use", !hw.restarts);
	spec.pcm_in_use = 0;
	hw.codec_refs = 1;
	plays(0x0011);
	check("in-use", !hw.restarts && hw.codec_refs == 1 && hw.codec_awake && !dev.audio.converter.stays);
	hw.codec_refs = 0;
	hw.no_state = true;
	unsigned int before = hw.waited;
	plays(0x0011);
	check("no-state", hw.restarts == 1 && hw.lit && !dev.audio.mutex.held &&
	      hw.waited - before == 5200 + 45);

	/* It does not help: the screen goes dark once, and again only after the sound was seen well */
	reset();
	plays(0x9817);
	hw.stopped = hw.stuck_for_ever = true;
	for (int i = 0; i < 20; i++)
		plays(i & 1 ? 0x9817 : 0x0011);
	check("only-once", hw.restarts == 1 && dev.audio.converter.stays);
	hw.stopped = hw.stuck_for_ever = false;
	plays(0x0011);
	hw.stopped = true;
	check("again-later", plays(0x0011) && hw.restarts == 2);

	/* It stops again at once: not one dark screen after another */
	reset();
	plays(0x9817);
	hw.stopped = true;
	open_pcm();
	close_pcm();
	check("not-in-a-row", hw.restarts == 1);
	hw.stopped = true;
	open_pcm();
	close_pcm();
	check("not-in-a-row", hw.restarts == 1 && !dev.audio.converter.stays);
	msleep(10000);
	check("not-in-a-row", plays(0x0011) && hw.restarts == 2);

	/* A state that passes, a register that does not answer, and other power that stays on */
	reset();
	plays(0x9817);
	hw.transient = hw.now + 20;
	check("passing-state", plays(0x0011) && !hw.restarts);
	hw.reads_fail = true;
	check("no-answer", plays(0x0011) && !hw.restarts);
	reset();
	plays(0x9817);
	hw.stopped = hw.other_power = true;
	plays(0x0011);
	check("power-stays", hw.restarts == 1 && dev.audio.converter.stays && hw.lit && hw.codec_awake);
}

int main(void)
{
	test_steps();
	test_stereo();
	test_others();
	test_restart();
	printf("Checks %u\n", checks);
	return !!failures;
}
