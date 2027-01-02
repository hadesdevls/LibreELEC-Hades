// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The sound of a Tiger Lake DisplayPort port, or one of the same display, through a converter to
 * HDMI (linux-9845, linux-9915). The included functions come from the patched kernel, of i915 and of the HDMI
 * codec driver. What is modelled is the display around them, as the reports of issues 56 and 76 and
 * the work on a Core i5-11320H describe it: a port that sends stereo in one layout and more channels
 * in another, that stops for good when the layout changes while it sends, that starts again only
 * when the display and the audio part are without power at the same time, and whose pin control is
 * read as 0 while it does not send.
 *
 * The kernel log of issue 94 adds to it, for an Alder Lake-S and the others of its kind, that after
 * a stream of more than two channels the display stops at the next change of layout with the port
 * off too, unless its sound went off as a change of mode has it. The model also has it stop a little
 * later, with the next stream already on its way.
 */
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t u32;
typedef uint8_t u8;
typedef uint16_t hda_nid_t;
#define BIT(n) (1u << (n))

enum transcoder { TRANSCODER_A };
enum { POWER_DOMAIN_AUDIO_PLAYBACK };
enum {
	AC_FMT_CHAN_MASK = 15, AC_FMT_TYPE_NON_PCM = 0x8000,
	AC_PINCTL_EPT = 3, AC_PINCTL_EPT_HBR = 3, AC_PINCTL_EPT_NATIVE = 0, PIN_OUT = 0x40,
	AC_PINCAP_HBR = BIT(27), AC_DIG3_ICT = 15, AC_WCAP_STRIPE = BIT(5),
	AC_VERB_GET_STREAM_FORMAT = 0xa00, AC_VERB_GET_CVT_CHAN_COUNT = 0xf2d,
	AC_VERB_GET_PIN_WIDGET_CONTROL = 0xf07, AC_VERB_SET_PIN_WIDGET_CONTROL = 0x707,
	AC_VERB_GET_DIGI_CONVERT_1 = 0xf0d, AC_VERB_SET_DIGI_CONVERT_3 = 0x73e,
	AC_VERB_SET_STRIPE_CONTROL = 0x724,
	AC_VERB_GET_CONV = 0xf06, AC_VERB_SET_HDMI_DIP_INDEX = 0x730, AC_VERB_GET_HDMI_DIP_XMIT = 0xf32,
};
enum { SNDRV_PCM_STREAM_PLAYBACK, SNDRV_PCM_STATE_DISCONNECTED = 8 };
enum { SILENT_STREAM_KAE = 1, SILENT_STREAM_I915 = 2 };
enum { DP_DS_PORT_TYPE_MASK = 7, DP_DS_PORT_TYPE_VGA = 1, DP_DS_PORT_TYPE_HDMI = 3 };
enum { REG_STATUS = 1, REG_VLD, REG_CHICKEN, REG_FIFO, REG_M, REG_CFG };
#define TGL_AUD_FIFO_STATUS REG_FIFO
#define TGL_AUD_M_READ_BACK(t) (REG_M + (t))
#define AUD_CONFIG_M_MASK 0xfffffu
#define TGL_AUD_BACKEND_STATUS REG_STATUS
#define TGL_AUD_BACKEND_STOPPED 0x00924924
#define HSW_AUD_PIN_ELD_CP_VLD REG_VLD
#define HSW_AUD_CFG(t) (REG_CFG + (t))
#define AUDIO_OUTPUT_ENABLE(t) (1u << (2 + 4 * (t)))
#define AUDIO_ELD_VALID(t) (1u << (0 + 4 * (t)))
#define AUD_CONFIG_N_VALUE_INDEX (1u << 29)
#define AUD_CONFIG_N_PROG_ENABLE (1u << 28)
#define AUD_CONFIG_UPPER_N_MASK (0xffu << 20)
#define AUD_CONFIG_LOWER_N_MASK (0xfffu << 4)
#define AUD_CHICKENBIT_REG3 REG_CHICKEN
#define DACBE_DISABLE_MIN_HBLANK_FIX (1u << 18)
#define intel_display_wa(d, wa) false
#define TGL 0x80862812
#define ADLP 0x8086281c
#define DG2 0x80862819
#define DISPLAY_VER(d) ((d)->version)

struct device { int id; };
struct ww { int dummy; };
struct drm_crtc { int id; };
struct intel_crtc_state {
	enum transcoder cpu_transcoder;
	bool dp;
	struct { struct drm_crtc *crtc; } uapi;
	int lane_count, port_clock, pipe_bpp;
	struct { struct { int crtc_clock; } adjusted_mode; } hw;
};
struct drm_connector_state;
struct intel_crtc { struct drm_crtc base; struct intel_crtc_state *config; };
struct intel_dp { unsigned char dpcd[16], downstream_ports[4]; bool hdmi_sink; };
struct intel_encoder { struct { struct drm_crtc *crtc; } base; struct intel_dp *dp; };
struct intel_audio_state { struct intel_encoder *encoder; };
struct mutex { bool held; };
struct intel_display {
	void *drm;
	int version;
	struct { bool tigerlake; } platform;
	struct { void *modeset_state; } restore;
	struct { struct { int cdclk; } hw; } cdclk;
	struct {
		struct mutex mutex;
		int power_refcount;
		struct { bool used, known, stays, ended, passes; unsigned long restarted; u32 held, before, off; } converter;
	} audio;
};
struct hdac_device { unsigned int vendor_id; };
struct delayed_work { unsigned long due; };
struct work_struct;
struct snd_pcm_substream;
struct snd_pcm { struct { struct snd_pcm_substream *substream; } streams[1]; };
struct hda_pcm { struct snd_pcm *pcm; };
struct hdmi_pcm { struct hda_pcm *pcm; bool prepare_failed; };
struct hda_codec;
struct hdmi_spec_per_pin {
	struct hdmi_pcm *pcm;
	struct mutex lock;
	hda_nid_t pin_nid, cvt_nid;
	int dev_id, channels, pcm_idx;
	struct hda_codec *codec;
	struct delayed_work look_work;
	bool setup, non_pcm, silent_stream, output_held;
	u8 held_ctl;
};
struct hdmi_spec {
	unsigned long pcm_in_use;
	int silent_stream_type;
	hda_nid_t vendor_nid;
	const int *port_map;
	int port_num, dev_num, pcm_used;
	struct mutex pcm_lock;
	bool intel_hsw_fixup, dyn_pin_out;
	struct hdmi_pcm pcm;
	struct hdmi_spec_per_pin pin;
	struct {
		void (*prepare)(struct hda_codec *, struct hdmi_spec_per_pin *);
		int (*setup_stream)(struct hda_codec *, hda_nid_t, hda_nid_t, int, u32, int);
		int (*pin_hbr_setup)(struct hda_codec *, hda_nid_t, int, bool);
		void (*before_open)(struct hda_codec *);
		void (*before_layout)(struct hda_codec *, struct hdmi_spec_per_pin *, unsigned int);
		void (*look)(struct hda_codec *, struct hdmi_spec_per_pin *);
		void (*pin_cvt_fixup)(struct hda_codec *, struct hdmi_spec_per_pin *, hda_nid_t);
		void (*silent_stream)(struct hda_codec *, struct hdmi_spec_per_pin *, bool);
	} ops;
};
struct hda_codec {
	struct hdmi_spec *spec;
	struct hdac_device core;
	int dp_mst, display_power_control, depop_delay, auto_runtime_pm;
};
struct snd_pcm_runtime { int channels, rate; };
struct snd_pcm_substream { struct snd_pcm_runtime *runtime; };
struct hda_pcm_stream { hda_nid_t nid; };

/* The display */
static struct {
	unsigned long now;		/* ms */
	bool lit, sending, stopped, stuck_for_ever, other_power, no_state;
	bool codec_awake, index, reads_fail, means_else;
	unsigned int format, tag, count, seen_layout;
	unsigned int ctl;		/* what the pin has; the rest, what it does while the port does not send */
	enum { MASKED, READS, CLEARED, LOST, DEAF } quiet_pin;
	bool pin_fails, off_meanwhile, no_audio;
	unsigned int next;		/* the format that is being set up */
	unsigned int speakers;		/* of the display: PCM of more channels goes out in these */
	unsigned int asked_wrong, pin_warnings;
	unsigned long output_off, dark;	/* since when; dark: display and audio part without power */
	unsigned int reads, holds, lets, restarts, waited, early, blind, codec_refs, said;
	unsigned long transient;	/* until when a passing state shows */
	bool pcm_lock;
	/* The others of that display (issue 94) */
	bool kin;
	bool wide_played;		/* more than two channels, since its sound last went off as it should */
	bool stops_late, busy_is_full;	/* busy_is_full: it says "stopped" while more than two channels play well */
	bool stamps, infoframe, quiet_infoframe;	/* quiet: lost where the port does not send */
	unsigned long stamps_off;
	unsigned int cleaned, cleaned_live, looks, ended;
} hw;
static struct intel_display dev;
static struct intel_crtc_state config = { .cpu_transcoder = TRANSCODER_A, .dp = true };
static struct intel_crtc crtc = { { 1 }, &config };
static struct intel_dp dp;
static struct intel_encoder port;
static struct intel_audio_state audio_state;
static struct hdmi_spec spec;
static struct hda_codec codec = { .spec = &spec };
static bool converter_layout_hold;

/* What goes out is of more than two channels by the format, and by the channels that are sent */
static unsigned int layout(void)
{
	return ((hw.format & AC_FMT_CHAN_MASK) > 1) + 2 * (hw.count > 1);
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
	if (layout() == hw.seen_layout)
		return;
	if (hw.lit && hw.codec_awake && (hw.sending || hw.now - hw.output_off < 42))
		hw.stopped = true;
	hw.seen_layout = layout();
}

/* What is done to the display and to the codec, one line each with its time */
static bool tracing;
#define trace(...) do { if (tracing) { printf("%lu ", hw.now); printf(__VA_ARGS__); putchar('\n'); } } while (0)

static unsigned int sent_channels(unsigned int format)
{
	unsigned int channels = 1 + (format & AC_FMT_CHAN_MASK);

	return !(format & AC_FMT_TYPE_NON_PCM) && channels > hw.speakers ? hw.speakers : channels;
}

static bool heard(void)
{
	return hw.lit && hw.codec_awake && hw.sending && hw.index && hw.stamps && hw.infoframe && hw.tag && !hw.stopped &&
	       hw.count == sent_channels(hw.format) - 1 && (hw.ctl & ~AC_PINCTL_EPT) == (PIN_OUT | 0x20) &&
	       (hw.ctl & AC_PINCTL_EPT) == ((hw.format & 0x800f) == 0x8007 ? AC_PINCTL_EPT_HBR : 0);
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
#define scoped_guard(kind, m) if (((void)(m), 1))
#define codec_warn(...) ((void)hw.pin_warnings++)
#define codec_info(c, ...) say(c, __VA_ARGS__)
#define get_pcm_rec(s, i) (get_hdmi_pcm(s, i)->pcm)
#define guard_pcm_stream_lock_irqsave(s) ((void)(s))
#define to_delayed_work(w) ((struct delayed_work *)(w))
#define container_of(p, type, member) ((type *)((char *)(p) - offsetof(type, member)))
#define test_bit(n, set) (!!(*(set) & BIT(n)))
#define cancel_delayed_work(w) ((void)((w)->due = 0))
#define schedule_delayed_work(w, ms) ((void)((w)->due = (w)->due ?: hw.now + (ms)))
#define snd_pcm_stop(s, state) ((void)(s), (void)(hw.ended += (state) == SNDRV_PCM_STATE_DISCONNECTED))
#define codec_dbg(...) ((void)0)
#define codec_has_acomp(c) true
#define hinfo_to_pin_index(c, h) 0
#define hinfo_to_pcm_index(c, h) 0
#define get_hdmi_pcm(s, i) (&(s)->pcm)
#define pin_cvt_fixup(c, p, nid) (c)->spec->ops.pin_cvt_fixup(c, p, nid)
#define check_non_pcm_per_cvt(c, nid) (!!(hw.next & 0x8000))
#define snd_hdac_sync_audio_rate(...) ((void)0)
#define get_wcaps(...) AC_WCAP_STRIPE
#define snd_hdac_get_stream_stripe_ctl(...) 1
#define snd_hda_query_pin_caps(...) AC_PINCAP_HBR
#define intel_haswell_enable_all_pins(...) ((void)0)
#define intel_haswell_fixup_enable_dp12(...) ((void)0)
#define i915_set_silent_stream NULL
#define enable_silent_stream false
#define parse_intel_hdmi(c) 0
#define intel_crtc_wait_for_next_vblank(c) msleep(17)
#define intel_audio_sdp_split_update(...) ((void)0)
#define pin_id_to_pin_index(c, nid, dev_id) 0
#define get_pin(s, i) ((void)(i), &(s)->pin)
#define haswell_verify_D0(...) ((void)0)
#define silent_stream_set_kae(...) ((void)0)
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

/* One device entry in the port, as there is behind a converter */
static int snd_hda_get_dev_select(struct hda_codec *c, hda_nid_t nid)
{
	return 0;
}

static int snd_hda_set_dev_select(struct hda_codec *c, hda_nid_t nid, int dev_id)
{
	return 0;
}

static int snd_hda_get_num_devices(struct hda_codec *c, hda_nid_t nid)
{
	return 0;
}

static struct intel_audio_state *find_audio_state(struct intel_display *display, int p, int pipe)
{
	return p == 3 && pipe == 0 && !hw.no_audio ? &audio_state : NULL;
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
	if (reg == REG_VLD)
		return hw.sending ? AUDIO_OUTPUT_ENABLE(TRANSCODER_A) : 0;
	if (reg == REG_FIFO || reg == REG_M || reg == REG_CFG)
		return 0;
	if (reg != REG_STATUS || !dev.audio.power_refcount)
		abort();
	hw.reads++;
	if (hw.reads_fail)
		return ~0u;
	if (hw.means_else)
		return 0x00924924;
	if (hw.now < hw.transient)
		return 0x00492112;
	if (hw.busy_is_full && hw.sending && hw.tag && (hw.format & AC_FMT_CHAN_MASK) > 1)
		return 0x00492484;
	if (hw.kin)
		return hw.stopped ? 0x004924a1 : hw.sending && hw.tag ? 0x00492482 : 0x00492492;
	return hw.stopped ? 0x00492912 : 0x00492092;
}

static void intel_de_rmw(struct intel_display *display, int reg, u32 clear, u32 set)
{
	trace("reg %d clear %08x set %08x", reg, clear, set);
	if (reg == REG_CFG && clear == AUD_CONFIG_N_VALUE_INDEX && !set) {
		hw.index = false;
		return;
	}
	if (reg == REG_CFG && clear == (AUD_CONFIG_UPPER_N_MASK | AUD_CONFIG_LOWER_N_MASK) &&
	    set == (AUD_CONFIG_N_PROG_ENABLE | AUD_CONFIG_N_VALUE_INDEX)) {
		hw.stamps = false;
		hw.stamps_off = hw.now;
		return;
	}
	if (hw.no_audio && (reg != REG_VLD || clear != AUDIO_OUTPUT_ENABLE(TRANSCODER_A)))
		return;		/* the rest of a mode set */
	if (reg != REG_VLD || (clear | set) != AUDIO_OUTPUT_ENABLE(TRANSCODER_A))
		abort();
	if (clear) {
		hw.holds++;
		/* As the manual has it: two frames without timestamps, and nothing is left behind */
		if (!hw.stamps && hw.now - hw.stamps_off >= 84)
			hw.wide_played = false;
		hw.sending = false;
		hw.output_off = hw.now;
		if (hw.quiet_pin == CLEARED)
			hw.ctl = 0;
	}
	if (set) {
		hw.lets++;
		/* A frame has to pass with the new layout before it is sent */
		hw.early += hw.now - hw.output_off < 84;
		hw.blind += !hw.index;
		hw.sending = true;
		if (hw.kin && hw.wide_played && !hw.stops_late)
			hw.stopped = true;
	}
}

static void hsw_audio_config_update(struct intel_encoder *encoder, const struct intel_crtc_state *c)
{
	if (encoder != &port || c != &config)
		abort();
	trace("timestamps");
	hw.index = hw.stamps = true;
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
	hw.lit = hw.sending = hw.index = hw.stamps = true;
	hw.wide_played = false;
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
	hw.format = hw.tag = hw.count = 0;
	hw.ctl = PIN_OUT | 0x20;	/* as it is set up again */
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
	if (verb == AC_VERB_GET_PIN_WIDGET_CONTROL) {
		if (nid != 6)
			abort();
		return hw.sending || hw.quiet_pin == READS ? hw.ctl : 0;
	}
	if (verb == AC_VERB_GET_HDMI_DIP_XMIT && nid == 6)
		return hw.infoframe ? 0xc0 : 0;
	if (nid != 3)
		abort();
	switch (verb) {
	case AC_VERB_GET_STREAM_FORMAT: return hw.format;
	case AC_VERB_GET_CVT_CHAN_COUNT: return hw.count;
	case AC_VERB_GET_DIGI_CONVERT_1: return 0;
	case AC_VERB_GET_CONV: return hw.tag << 4;
	default: abort();
	}
}

static int snd_hda_codec_write(struct hda_codec *c, int nid, int flags, int verb, unsigned int value)
{
	trace("verb %x %03x %x", nid, verb, value);
	if (verb == AC_VERB_SET_DIGI_CONVERT_3 || verb == AC_VERB_SET_STRIPE_CONTROL ||
	    verb == AC_VERB_SET_HDMI_DIP_INDEX)
		return 0;
	if (nid != 6 || verb != AC_VERB_SET_PIN_WIDGET_CONTROL)
		abort();
	if (hw.pin_fails)
		return -EIO;
	if (hw.sending ? hw.quiet_pin != DEAF : hw.quiet_pin < LOST)
		hw.ctl = value;
	return 0;
}

static void i915_pin_cvt_fixup(struct hda_codec *c, struct hdmi_spec_per_pin *per_pin, hda_nid_t cvt)
{
}

/* The channels that the converter sends change here, before the stream is set up */
static void snd_hda_hdmi_setup_audio_infoframe(struct hda_codec *c, struct hdmi_spec_per_pin *per_pin,
					       bool non_pcm)
{
	trace("infoframe and channels for %04x", hw.next);
	hw.count = sent_channels(hw.next) - 1;
	hw.infoframe = hw.sending || !hw.quiet_infoframe;
	look_at_the_layout();
}

/* The converter lets go of the stream that ended: of its format too, which is a change of layout */
static void __snd_hda_codec_cleanup_stream(struct hda_codec *c, hda_nid_t nid, int now)
{
	if (nid != 3 || !now)
		abort();
	trace("cleanup");
	hw.cleaned++;
	hw.cleaned_live += hw.sending;
	hw.tag = hw.format = 0;
	look_at_the_layout();
}

static void a_look_at_the_state(void);
static void snd_hda_codec_setup_stream(struct hda_codec *c, hda_nid_t nid, u32 tag, int channel, int format)
{
	if (nid != 3)
		abort();
	trace("stream %u format %04x", tag, format);
	hw.tag = tag;
	hw.format = format;
	look_at_the_layout();
	a_look_at_the_state();
}

static int snd_hdac_acomp_hold_output(struct hdac_device *c, hda_nid_t nid, int dev_id, bool hold);
static bool snd_hdac_acomp_output_stuck(struct hdac_device *c);
static int snd_hdac_acomp_restart_output(struct hdac_device *c);
static bool snd_hdac_acomp_output_stopped(struct hdac_device *c, hda_nid_t nid, int dev_id);

#include <driver.inc>

/* A commit in the middle of it: it checks the state of the display, or turns the sound off */
static void a_look_at_the_state(void)
{
	if (hw.off_meanwhile) {
		hw.no_audio = true;
		hsw_audio_codec_disable(&port, &config, NULL);
	}
	hw.asked_wrong += intel_audio_output_enabled(&dev, TRANSCODER_A) == hw.no_audio;
}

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

static bool snd_hdac_acomp_output_stopped(struct hdac_device *c, hda_nid_t nid, int dev_id)
{
	hw.looks++;
#ifdef WITHOUT_9915
	return false;
#else
	return intel_audio_component_output_stopped(&gpu, nid == 6 ? 3 : 1, dev_id);
#endif
}

static unsigned int checks, failures;
static const char *failed[64];
static void check(const char *group, bool passed)
{
	checks++;
	if (passed)
		return;
	for (unsigned int i = 0; i < failures; i++)
		if (!strcmp(failed[i], group))
			return;
	if (failures == 64)
		abort();
	failed[failures++] = group;
	printf("FAIL %s\n", group);
}

/* The PC of issues 56 and 76: a menu in stereo on a port through a converter */
static void reset_as(unsigned int id)
{
	static struct snd_pcm_runtime playing;
	static struct snd_pcm_substream stream = { &playing };
	static struct snd_pcm device = { { { &stream } } };
	static struct hda_pcm record = { &device };

	memset(&hw, 0, sizeof(hw));
	memset(&dev, 0, sizeof(dev));
	memset(&spec, 0, sizeof(spec));
	memset(&dp, 0, sizeof(dp));
	dev.version = 12;
	dev.platform.tigerlake = id == TGL;
	hw.kin = id != TGL;
	dp.dpcd[5] = 1;
	dp.downstream_ports[0] = 8 | DP_DS_PORT_TYPE_HDMI;
	dp.hdmi_sink = true;
	config.uapi.crtc = &crtc.base;
	port.base.crtc = &crtc.base;
	port.dp = &dp;
	audio_state.encoder = &port;
	config.dp = true;
	codec.core.vendor_id = id;
	spec.pcm.pcm = &record;
	spec.pcm_used = 2;
	spec.pin = (struct hdmi_spec_per_pin) { .pcm = &spec.pcm, .pin_nid = 6, .cvt_nid = 3,
						.pcm_idx = 1, .codec = &codec };
	spec.ops.pin_hbr_setup = snd_hda_hdmi_pin_hbr_setup;
	if (intel_hsw_common_init(&codec, 2, NULL, 0, 4, false))
		abort();
	converter_layout_hold = true;
	hw.ctl = PIN_OUT | 0x20;
	hw.speakers = 8;
	hw.now = 100000;
	hw.lit = hw.sending = hw.index = hw.stamps = hw.infoframe = true;
	pm_runtime_get_sync(&codec_device);
	hw.codec_refs = 0;
}

static void reset(void)
{
	reset_as(TGL);
}

/* As the sound card does it: the codec awake, then the PCM of the HDMI driver */
static void open_pcm(void)
{
	pm_runtime_get_sync(&codec_device);
	if (spec.ops.before_open)
		spec.ops.before_open(&codec);
	hw.pcm_lock = true;
	spec.pcm_in_use |= 2;
	hw.pcm_lock = false;
}

static int prepare(unsigned int format)
{
	static unsigned int tag;
	static struct snd_pcm_runtime runtime;
	static struct snd_pcm_substream substream = { &runtime };
	static struct hda_pcm_stream converter = { 3 };

	hw.next = format;
	runtime.channels = 1 + (format & AC_FMT_CHAN_MASK);
	hw.pcm_lock = true;
	int rc = snd_hda_hdmi_generic_pcm_prepare(&converter, &codec, 1 + (++tag & 7), format, &substream);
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
	hw.wide_played |= sound && (format & AC_FMT_CHAN_MASK) > 1;
	msleep(5000);
	sound &= heard();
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
	      !hw.early && !hw.blind && !dev.audio.mutex.held && !hw.pin_warnings);
	check("state", !hw.asked_wrong && !dev.audio.converter.held);

	/* Five channels and one change like any other of the kind, and a stream like the last does not */
	reset();
	check("5.1", plays(0x0015) && hw.holds == 1);
	check("same", plays(0x0015) && hw.holds == 1 && hw.waited == 2 * 5200 + 135);
	check("7.1-after-5.1", plays(0x0017) && hw.holds == 2);

	/* What fails to be set up is let go of all the same */
	reset();
	hw.pin_fails = true;
	open_pcm();
	check("failed-setup", prepare(0x9817) == -EIO && hw.holds == 1 && hw.lets == 1 && hw.index &&
	      hw.sending && spec.pcm.prepare_failed && !spec.pin.output_held);
	hw.pin_fails = false;
	check("failed-setup", !prepare(0x9817) && heard() && !spec.pcm.prepare_failed);
	close_pcm();

	/* The format of a stream that ended is cleaned up on its own, what the converter sends is not */
	reset();
	plays(0x9817);
	hw.format = 0;
	hw.seen_layout = layout();
	check("cleaned-up", plays(0x0011) && hw.holds == 2);
	check("cleaned-up", plays(0x0011) && hw.holds == 2);

	/* A display of two speakers: eight channels are played, and two of them go out */
	reset();
	hw.speakers = 2;
	check("two-speakers", plays(0x0017) && plays(0x0011) && plays(0x0017) && hw.holds == 3 && !hw.stopped);

	/* The display goes off in the middle: nothing is turned on for it, and nothing says that it is on */
	reset();
	hw.off_meanwhile = true;
	open_pcm();
	check("mode-set", !prepare(0x9817) && hw.holds == 2 && !hw.lets && !hw.sending && !hw.asked_wrong &&
	      !dev.audio.converter.held && !spec.pin.output_held);
	close_pcm();
}

/* The pin of a port that does not send: read as 0 or not, cleared, or deaf to what is written to it */
static void test_pin(void)
{
	static const unsigned int codecs[] = { TGL, 0x80862814, 0x80862815, 0x80862816, 0x80862818 };
	static const unsigned int formats[] = { 0x0011, 0x9817, 0x0011, 0x0017, 0x9817, 0x0017, 0x9811, 0x9817 };

	for (unsigned int i = 0; i < 5; i++)
		for (int quiet = MASKED; quiet <= LOST; quiet++) {
			reset_as(codecs[i]);
			hw.quiet_pin = quiet;
			for (unsigned int f = 0; f < 8; f++)
				check("pin", plays(formats[f]));
			check("pin", !hw.pin_warnings && !hw.restarts && hw.holds == hw.lets);
		}

	/* It does not take it at all: said, and refused where a pin is read back without a converter too */
	for (int kin = 0; kin < 2; kin++) {
		reset_as(kin ? 0x80862815 : TGL);
		hw.quiet_pin = DEAF;
		open_pcm();
		check("pin-refused", prepare(0x9817) == (kin ? 0 : -EIO) && hw.pin_warnings == 1 &&
		      hw.holds == 1 && hw.lets == 1 && spec.pcm.prepare_failed == !kin);
		close_pcm();
	}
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
	for (int other = 0; other < 10; other++) {
		reset_as(other == 0 ? ADLP : other == 9 ? DG2 : TGL);
		switch (other) {
		case 1: dev.version = 13; break;
		case 2: dp.dpcd[5] = 0; dp.downstream_ports[0] = 0; dp.hdmi_sink = false; break;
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

	/* A converter that does not say that it is one, with an HDMI display behind it */
	reset();
	dp.dpcd[5] = 0;
	dp.downstream_ports[0] = 0;
	check("undeclared", plays(0x9817) && hw.holds == 1 && plays(0x0011) && hw.holds == 2);
}

/* Issue 94, Alder Lake-S, and the others of that display: the same, once the register was seen to be the same */
static void test_kin(void)
{
	static const unsigned int codecs[] = { 0x80862814, 0x80862815, 0x80862816, 0x80862818 };

	for (unsigned int i = 0; i < 4; i++)
		for (int passing = 0; passing < 2; passing++) {
			reset_as(codecs[i]);
			check("kin", plays(0x8011) && !hw.holds);
			if (passing)
				hw.transient = hw.now + 20;	/* at the first change; the next one shows it */
			check("kin", plays(0x9817) && plays(0x8011) && plays(0x0011) &&
			      hw.holds == 2 && hw.lets == 2 && !hw.restarts);
			hw.stopped = true;
			check("kin", plays(0x0011) && hw.restarts == 1);
		}

	/* What says "stopped" from the start says something else, or nothing: no screen goes dark for it */
	for (int silent = 0; silent < 2; silent++) {
		reset_as(0x80862815);
		hw.means_else = !silent;
		hw.reads_fail = silent;
		check("means-else", plays(0x9817) && plays(0x0011) && plays(0x9817) && !hw.restarts);
		hw.reads_fail = false;
		hw.means_else = true;
		check("means-else", plays(0x0011) && !hw.restarts);
	}
}

/* A second into a stream, the work of its pin is done */
static void time_passes(unsigned int ms)
{
	for (unsigned int i = 0; i < ms; i += 20) {
		msleep(20);
		if (!spec.pin.look_work.due || hw.now < spec.pin.look_work.due)
			continue;
		spec.pin.look_work.due = 0;
#ifndef WITHOUT_9915
		hdmi_look((struct work_struct *)&spec.pin.look_work);
#endif
	}
}

#ifndef WITHOUT_9915
/* As Kodi does it: a stream whose device went is closed, and opened again in the same format */
static bool plays_on(unsigned int format)
{
	unsigned int ended = hw.ended;
	bool sound;

	open_pcm();
	prepare(format);
	hw.wide_played |= (format & AC_FMT_CHAN_MASK) > 1 && heard();
	if (hw.stops_late && (format & AC_FMT_CHAN_MASK) < 2 && hw.holds > 1 && !hw.restarts) {
		time_passes(300);
		hw.stopped = true;
	}
	time_passes(2000);
	if (hw.ended != ended) {
		close_pcm();
		open_pcm();
		prepare(format);
		time_passes(2000);
	}
	sound = heard();
	close_pcm();
	return sound;
}

/* Issue 94 as its log has it: AC-3, TrueHD and AC-3 again in the middle of a film */
static void test_film(void)
{
	static const unsigned int codecs[] = { 0x80862814, 0x80862815, 0x80862816, 0x80862818 };

	for (unsigned int i = 0; i < 4; i++) {
		reset_as(codecs[i]);
		check("film", plays_on(0x0011) && plays_on(0x8011) && plays_on(0x9817) && plays_on(0x8011) &&
		      plays_on(0x9817) && plays_on(0x0011));
		check("film", !hw.stopped && !hw.restarts && !hw.ended && hw.holds == 4 && hw.lets == 4);
		/* The stream that ended is let go of with the port off, and the port sends after a frame of the next */
		check("film-order", hw.cleaned == 4 && !hw.cleaned_live && !hw.early && hw.stamps && hw.index &&
		      !dev.audio.converter.held);
		/* A line for the first change, and two for each */
		check("film-log", hw.looks == 4 && hw.said == 1 + 2 * 4 && !hw.pin_warnings);

		/* What the port lost of the infoframe while it did not send is written again */
		reset_as(codecs[i]);
		hw.quiet_infoframe = true;
		check("infoframe", plays_on(0x9817) && plays_on(0x8011));

		/* It stops once the stream runs: that one ends, and comes back with its sound */
		reset_as(codecs[i]);
		hw.stops_late = true;
		check("stops-late", plays_on(0x8011) && plays_on(0x9817) && plays_on(0x8011) &&
		      hw.restarts == 1 && hw.ended == 1 && !hw.stopped && dev.audio.power_refcount == 1);
		check("stops-late", plays_on(0x0011) && hw.restarts == 1 && hw.ended == 1 && !dev.audio.converter.passes);

		/* It does not come back: one dark screen, and no stream that ends time and again */
		reset_as(codecs[i]);
		hw.stops_late = hw.stuck_for_ever = true;
		plays_on(0x8011);
		plays_on(0x9817);
		plays_on(0x8011);
		for (int n = 0; n < 6; n++)
			plays_on(n & 1 ? 0x8011 : 0x9817);
		check("stays-stopped", hw.restarts == 1 && hw.ended == 1 && dev.audio.converter.stays);

		/* It says "stopped" while TrueHD is heard, and no longer after it: one stream ends, and no other */
		reset_as(codecs[i]);
		hw.busy_is_full = true;
		check("full-while-busy", plays_on(0x9817) && hw.ended == 1 && !hw.restarts);
		check("full-while-busy", plays_on(0x8011) && plays_on(0x9817) && plays_on(0x0011) && hw.ended == 1 &&
		      !hw.restarts && hw.looks == 4);

		/* A state that passes, a display that means something else by it, and one that went off */
		reset_as(codecs[i]);
		open_pcm();
		prepare(0x9817);
		msleep(1000);
		hw.transient = hw.now + 40;
		time_passes(1000);
		check("late-passing", hw.looks == 1 && !hw.ended);
		close_pcm();
		reset_as(codecs[i]);
		hw.means_else = true;
		plays_on(0x9817);
		plays_on(0x8011);
		check("late-means-else", hw.looks == 2 && !hw.ended && !hw.restarts);
		reset_as(codecs[i]);
		open_pcm();
		prepare(0x9817);
		port.base.crtc = NULL;
		time_passes(1100);
		check("late-off", hw.looks == 1 && !hw.ended && !dev.audio.mutex.held && hw.said == 2);
		port.base.crtc = &crtc.base;
		close_pcm();

		/* A stream that closed within the second is not looked at */
		reset_as(codecs[i]);
		open_pcm();
		prepare(0x9817);
		close_pcm();
		time_passes(2000);
		check("closed", !hw.looks && !hw.ended);

		/* A native HDMI port of that display, and the option off: nothing at all */
		for (int off = 0; off < 2; off++) {
			reset_as(codecs[i]);
			config.dp = off;
			converter_layout_hold = !off;
			plays_on(0x9817);
			plays_on(0x0011);
			check("kin-native", !hw.holds && !hw.cleaned && !hw.looks && !hw.reads && !hw.said);
		}
	}

	/* Tiger Lake: none of it */
	reset();
	check("tiger-lake", plays_on(0x9817) && plays_on(0x8011) && plays_on(0x9817) && !hw.cleaned &&
	      !hw.looks && hw.said == 1);
}
#endif

/* All that is done on a Tiger Lake, to compare it with what was done without linux-9915 */
static void tell_all(void)
{
	static const unsigned int formats[] = { 0x0011, 0x8011, 0x9817, 0x0011, 0x0017, 0x9817, 0x8011, 0x0015, 0x0011 };

	tracing = true;
	for (int quiet = MASKED; quiet <= DEAF; quiet++)
		for (int stops = 0; stops < 3; stops++) {
			reset();
			hw.quiet_pin = quiet;
			for (unsigned int i = 0; i < 9; i++) {
				hw.stopped |= stops == 1 && i == 5;
				hw.transient = stops == 2 && i == 4 ? hw.now + 20 : 0;
				plays(formats[i]);
				time_passes(3000);
			}
			printf("%u %u %u %u %u\n", hw.restarts, hw.reads, hw.said, hw.pin_warnings, hw.waited);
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

int main(int argc, char **argv)
{
	if (argc > 1) {
		tell_all();
		return 0;
	}
	test_steps();
	test_pin();
	test_stereo();
	test_others();
	test_kin();
	test_restart();
#ifndef WITHOUT_9915
	test_film();
#endif
	printf("Checks %u\n", checks);
	return !!failures;
}
