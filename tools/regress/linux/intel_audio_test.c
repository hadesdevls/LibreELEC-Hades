// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * The included functions come from the patched kernel. Model only the ALSA
 * environment, the sink and the HDA verbs. No system audio device is used.
 */
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t u32;
typedef uint64_t u64;
typedef uint16_t hda_nid_t;
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define BIT(i) (1UL << (i))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define test_bit(i, p) (*(p) & BIT(i))
#define set_bit(i, p) (*(p) |= BIT(i))
#define clear_bit(i, p) (*(p) &= ~BIT(i))

enum {
	SNDRV_PCM_RATE_32000 = BIT(5), SNDRV_PCM_RATE_44100 = BIT(6),
	SNDRV_PCM_RATE_48000 = BIT(7), SNDRV_PCM_RATE_88200 = BIT(9),
	SNDRV_PCM_RATE_96000 = BIT(10), SNDRV_PCM_RATE_176400 = BIT(11),
	SNDRV_PCM_RATE_192000 = BIT(12), SNDRV_PCM_RATE_128000 = BIT(19),
	SNDRV_PCM_FMTBIT_S16_LE = BIT(2), SNDRV_PCM_FMTBIT_S32_LE = BIT(10),
	AUDIO_CODING_TYPE_LPCM = 1, AUDIO_CODING_TYPE_EAC3 = 10,
	AUDIO_CODING_TYPE_DTS_HD = 11, AUDIO_CODING_TYPE_MLP = 12,
	ELD_PCM_BITS_20 = BIT(2), ELD_PCM_BITS_24 = BIT(3),
	AC_FMT_CHAN_MASK = 15, AC_FMT_TYPE_NON_PCM = BIT(15),
	AC_PINCTL_EPT = 3, AC_PINCTL_EPT_HBR = 3, AC_PINCTL_EPT_NATIVE = 0,
	AC_PINCAP_HBR = BIT(27), AC_DIG3_ICT = 15, AC_WCAP_STRIPE = BIT(5), PIN_OUT = BIT(6),
	AC_VERB_GET_PIN_WIDGET_CONTROL, AC_VERB_SET_PIN_WIDGET_CONTROL,
	AC_VERB_GET_DIGI_CONVERT_1, AC_VERB_SET_DIGI_CONVERT_3, AC_VERB_SET_STRIPE_CONTROL,
	SILENT_STREAM_I915, SILENT_STREAM_KAE,
	TGL = 0x80862812, ADLP = 0x8086281c,
};

struct snd_cea_sad { unsigned int format, channels, rates, sample_bits; };
struct snd_parsed_hdmi_eld { int sad_count; struct snd_cea_sad sad[2]; };
struct hdmi_eld {
	bool eld_valid, monitor_present;
	int eld_size;
	unsigned char eld_buffer[8];
	struct snd_parsed_hdmi_eld info;
};
struct hda_pcm_stream {
	hda_nid_t nid;
	unsigned int channels_min, channels_max, maxbps, rates;
	u64 formats;
};
struct snd_pcm_runtime { struct hda_pcm_stream hw; unsigned int channels, rate; };
struct snd_pcm_substream { struct snd_pcm_runtime *runtime; int stripe; };
struct snd_pcm { struct { struct snd_pcm_substream *substream; } streams[1]; };
struct hda_pcm { struct snd_pcm *pcm; struct hda_pcm_stream stream[1]; };
struct hdmi_pcm { struct hda_pcm *pcm; unsigned int channels_beyond_eld; };
struct hdmi_spec_per_cvt {
	bool assigned, silent_stream;
	hda_nid_t cvt_nid;
	unsigned int channels_min, channels_max, maxbps, rates;
	u64 formats;
};
struct hdmi_spec_per_pin {
	struct hda_codec *codec;
	struct hdmi_pcm *pcm;
	struct hdmi_eld sink_eld;
	hda_nid_t pin_nid, cvt_nid, mux_nids[2];
	int dev_id, pcm_idx, prev_pcm_idx, mux_idx, num_mux_nids;
	int lock, channels;
	unsigned char chmap[8];
	bool setup, non_pcm, silent_stream, chmap_set;
};
struct hdmi_spec {
	int pcm_used, pcm_lock, num_pins, num_cvts, silent_stream_type;
	bool static_pcm_mapping, intel_hsw_fixup, dyn_pin_out;
	unsigned long pcm_in_use, pcm_bitmap;
	struct hdmi_pcm slots[2];
	struct hdmi_spec_per_pin pins[2];
	struct hdmi_spec_per_cvt cvts[2];
	struct {
		void (*pin_cvt_fixup)(struct hda_codec *, struct hdmi_spec_per_pin *, hda_nid_t);
		int (*pin_hbr_setup)(struct hda_codec *, hda_nid_t, int, bool);
		void (*prepare)(struct hda_codec *, struct hdmi_spec_per_pin *);
		int (*setup_stream)(struct hda_codec *, hda_nid_t, hda_nid_t, int, u32, int);
	} ops;
};
struct hda_codec { struct hdmi_spec *spec; struct { unsigned int vendor_id; } core; };

static struct hdmi_spec state;
static struct hda_codec card = { .spec = &state };
static struct snd_pcm_runtime runtime;
static struct snd_pcm_substream stream = { .runtime = &runtime };
static struct snd_pcm pcm = { .streams = { { &stream } } };
static struct hda_pcm records[2];
static bool static_hdmi_pcm;
static struct {
	unsigned int ctl, digital, reads, writes, warnings, recovered, frames, routing, sync_rate;
	unsigned int stream_tag, format, waits, disabled, enabled, no_pin;
	bool selection_failed, stale_entry, write_error, dropped, no_hbr, non_pcm, wrong_entry;
	int selected, expected, fail_read, verify_entry;
} hw;

#define get_pin(s, i) (&(s)->pins[i])
#define get_cvt(s, i) (&(s)->cvts[i])
#define get_hdmi_pcm(s, i) (&(s)->slots[i])
#define get_pcm_rec(s, i) ((s)->slots[i].pcm)
#define guard(mutex) (void)
#define scoped_guard(mutex, p) if (1)
#define snd_BUG_ON(cond) (cond)
#define codec_warn(...) ((void)hw.warnings++)
#define codec_dbg(...) ((void)0)
#define codec_info(c, msg, ...) do { if (strstr(msg, "enabled again")) hw.recovered++; } while (0)
#define get_wcaps(c, nid) AC_WCAP_STRIPE
#define azx_stream(s) (s)
#define get_azx_dev(s) (s)
#define snd_pcm_hw_constraint_step(...) ((void)0)
#define snd_hda_codec_write_cache(...) ((void)hw.routing++)
#define snd_hda_spdif_ctls_assign(...) ((void)hw.routing++)
#define snd_hda_spdif_ctls_unassign(...) ((void)hw.routing++)
#define snd_hdac_get_stream_stripe_ctl(...) 1
#define check_non_pcm_per_cvt(c, nid) hw.non_pcm
#define snd_hda_query_pin_caps(c, nid) (hw.no_hbr ? 0 : AC_PINCAP_HBR)
#define snd_parse_eld(...) 0
#define snd_show_eld(...) ((void)0)
#define snd_ctl_notify(...) ((void)0)
#define pin_idx_to_pcm_jack(...) NULL
#define snd_jack_report(...) ((void)0)
#define schedule_delayed_work(...) ((void)hw.waits++)
#define codec_has_acomp(c) true
#define snd_hdac_sync_audio_rate(c, nid, dev, hz) ((void)(hw.sync_rate = (hz)))
#define pin_id_to_pin_index snd_hda_hdmi_pin_id_to_pin_index
#define haswell_verify_D0(...) ((void)0)
#define intel_verify_pin_cvt_connect(...) ((void)0)
#define intel_not_share_assigned_cvt(...) ((void)0)
#define intel_not_share_assigned_cvt_nid(...) ((void)hw.no_pin++)
#define silent_stream_set_kae(c, p, on) ((void)((on) ? hw.enabled++ : hw.disabled++))
#define usleep_range(...) ((void)hw.waits++)

static void snd_hda_hdmi_setup_audio_infoframe(struct hda_codec *codec,
					       struct hdmi_spec_per_pin *p, bool non_pcm)
{
	if (!p->channels)
		return;
	p->non_pcm = non_pcm;
	hw.frames++;
}

static void snd_hda_codec_setup_stream(struct hda_codec *codec, int nid,
				       u32 tag, int channel, int format)
{
	hw.stream_tag = tag;
	hw.format = format;
}

static int snd_hda_set_dev_select(struct hda_codec *codec, int nid, int dev)
{
	if (hw.selection_failed)
		return -EIO;
	if (!hw.stale_entry)
		hw.selected = dev;
	return 0;
}

#define snd_hda_get_dev_select(c, nid) (++hw.verify_entry, hw.selected)

static unsigned int snd_hda_codec_read(struct hda_codec *codec, int nid, int flags,
				       int verb, int value)
{
	if (verb == AC_VERB_GET_DIGI_CONVERT_1)
		return hw.digital << 16;
	if (verb != AC_VERB_GET_PIN_WIDGET_CONTROL)
		abort();
	if (hw.selected != hw.expected || nid != 5)
		hw.wrong_entry = true;
	return ++hw.reads == (unsigned int)hw.fail_read ? ~0U : hw.ctl;
}

static int snd_hda_codec_write(struct hda_codec *codec, int nid, int flags,
			       int verb, unsigned int value)
{
	if (verb == AC_VERB_SET_DIGI_CONVERT_3) {
		hw.digital = value;
		return 0;
	}
	if (verb == AC_VERB_SET_STRIPE_CONTROL)
		return 0;
	if (verb != AC_VERB_SET_PIN_WIDGET_CONTROL)
		abort();
	if (hw.selected != hw.expected || nid != 5)
		hw.wrong_entry = true;
	hw.writes++;
	if (hw.write_error)
		return -EIO;
	if (!hw.dropped)
		hw.ctl = value;
	return 0;
}

#include <driver.inc>

static unsigned int checks, failures;
static const char *failed[32];
static void check(const char *group, bool passed)
{
	checks++;
	if (passed)
		return;
	for (unsigned int i = 0; i < failures; ++i)
		if (!strcmp(failed[i], group))
			return;
	if (failures == ARRAY_SIZE(failed))
		abort();
	failed[failures++] = group;
	printf("FAIL %s\n", group);
}

static struct hdmi_spec_per_pin *reset(unsigned int id, unsigned int control)
{
	struct hdmi_spec_per_pin *p = &state.pins[1];

	memset(&state, 0, sizeof(state));
	memset(records, 0, sizeof(records));
	memset(&runtime, 0, sizeof(runtime));
	memset(&hw, 0, sizeof(hw));
	static_hdmi_pcm = false;
	stream.stripe = 0;
	card.core.vendor_id = id;
	state.pcm_used = state.num_pins = state.num_cvts = 2;
	state.pcm_bitmap = BIT(0) | BIT(1);
	state.pcm_in_use = BIT(0);
	state.intel_hsw_fixup = true;
	state.silent_stream_type = id == ADLP ? SILENT_STREAM_KAE : SILENT_STREAM_I915;
	state.ops.pin_cvt_fixup = i915_pin_cvt_fixup;
	state.ops.pin_hbr_setup = hdmi_pin_hbr_setup;
	state.ops.prepare = i915_hsw_prepare;
	state.ops.setup_stream = i915_hsw_setup_stream;
	for (int i = 0; i < 2; ++i) {
		state.slots[i].pcm = &records[i];
		state.pins[i].codec = &card;
		state.pins[i].pin_nid = 5;
		state.pins[i].dev_id = state.pins[i].pcm_idx = i;
		state.pins[i].pcm = &state.slots[i];
		state.pins[i].prev_pcm_idx = -1;
	}
	records[1].pcm = &pcm;
	state.cvts[0].assigned = true;
	state.cvts[0].cvt_nid = 2;
	state.cvts[1] = (struct hdmi_spec_per_cvt) {
		.cvt_nid = 3, .channels_min = 2, .channels_max = 8, .maxbps = 24,
		.rates = SNDRV_PCM_RATE_48000 | SNDRV_PCM_RATE_192000 | SNDRV_PCM_RATE_176400,
		.formats = SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S32_LE,
	};
	p->num_mux_nids = 2;
	p->mux_nids[0] = 2;
	p->mux_nids[1] = 3;
	p->sink_eld = (struct hdmi_eld) {
		.eld_valid = true, .monitor_present = true, .eld_size = 4,
		.info = { .sad_count = 1, .sad = {
			{ AUDIO_CODING_TYPE_LPCM, 2, SNDRV_PCM_RATE_48000, ELD_PCM_BITS_24 }
		} }
	};
	hw.expected = 1;
	hw.ctl = control;
	hw.digital = 0xa0;
	return p;
}

static void test_models(void)
{
	for (size_t i = 0; i < ARRAY_SIZE(models); ++i) {
		unsigned int id = models[i];
		bool affected = id == TGL || id == ADLP;
		const char *group = id == TGL ? "tiger-lake" :
			id == ADLP ? "alder-lake" : "other-codecs";

		for (unsigned int ctl = 0; ctl < 256; ++ctl) {
			struct hdmi_spec_per_pin *p = reset(id, ctl);
			unsigned int change = affected && !(ctl & PIN_OUT);

			p->cvt_nid = records[1].stream->nid = 3;
			state.pcm_in_use |= BIT(1);
			pin_cvt_fixup(&card, p, 0);
			check(group, hw.ctl == (affected ? ctl | PIN_OUT : ctl) &&
			      hw.writes == change &&
			      hw.recovered == change && !hw.warnings && !hw.wrong_entry &&
			      !hw.waits);
			check("read-count", hw.reads == affected + change);
			pin_cvt_fixup(&card, p, 0);
			check(group, hw.writes == change && hw.recovered == change && !hw.waits);
			check("read-count", hw.reads == 2 * affected + change &&
			      hw.verify_entry == (int)change);
		}
	}
}

static void test_faults(unsigned int id)
{
	for (int fault = 0; fault < 17; ++fault) {
		struct hdmi_spec_per_pin *p = reset(id, 3);
		p->cvt_nid = records[1].stream->nid = 3;
		state.pcm_in_use |= BIT(1);
		switch (fault) {
		case 0: p->pcm_idx = -1; break;
		case 1: state.pcm_used = 1; break;
		case 2: state.pcm_in_use = BIT(0); break;
		case 3: p->cvt_nid = 0; break;
		case 4: p->sink_eld.eld_valid = false; break;
		case 5: p->sink_eld.monitor_present = false; break;
		case 6: hw.selection_failed = true; break;
		case 7: hw.fail_read = 1; break;
		case 8: hw.ctl = 0x100; break;
		case 9: hw.write_error = true; break;
		case 10: hw.dropped = true; break;
		case 11: hw.fail_read = 2; break;
		case 12: p->pcm = &state.slots[0]; break;
		case 13: records[1].stream->nid = 2; break;
		case 14: state.slots[1].pcm = NULL; break;
		case 15: hw.stale_entry = true; break;
		case 16: p->dev_id = -1; break;
		}
		pin_cvt_fixup(&card, p, 0);
		if (fault == 15)
			check("entry", !hw.writes && hw.ctl == 3 && !hw.recovered);
		else if (fault < 7 || fault > 11)
			check("eligibility", !hw.reads && !hw.writes && hw.ctl == 3);
		else
			check("failed-commands", hw.reads == (fault >= 10 ? 2U : 1U) &&
			      hw.writes == (unsigned int)(fault >= 9) &&
			      hw.warnings == (unsigned int)(fault >= 9) && !hw.recovered &&
			      hw.ctl == (fault == 8 ? 0x100U : fault == 11 ? 0x43U : 3U) &&
			      !hw.waits && !hw.wrong_entry);
	}
}

static int open_pcm(void)
{
	return hdmi_pcm_open(records[1].stream, &card, &stream);
}

static void close_pcm(void)
{
	check("close", !hdmi_pcm_close(records[1].stream, &card, &stream) &&
	      state.pcm_in_use == BIT(0) && state.cvts[0].assigned &&
	      !state.cvts[1].assigned && !records[1].stream->nid &&
	      !state.pins[1].setup && !stream.stripe);
}

static void reconnect(struct hdmi_spec_per_pin *p, unsigned int ctl)
{
	struct hdmi_eld valid = p->sink_eld, gone = {0};

	update_eld(&card, p, &gone, 0);
	hw.ctl = ctl;
	update_eld(&card, p, &valid, 0);
}

static void test_open(void)
{
	for (int cause = 0; cause < 3; ++cause) {
		struct hdmi_spec_per_pin *p = reset(TGL, 0);
		struct hdmi_spec_per_cvt saved = state.cvts[1];
		/* Reject empty intersections. A higher minimum is a synthetic boundary. */
		if (cause == 0)
			state.cvts[1].rates = SNDRV_PCM_RATE_192000;
		if (cause == 1) {
			p->sink_eld.info.sad[0].sample_bits = 0;
			state.cvts[1].formats = SNDRV_PCM_FMTBIT_S32_LE;
		}
		if (cause == 2)
			state.cvts[1].channels_min = 4;
		state.slots[1].channels_beyond_eld = 8;
		int result = open_pcm();
		check("rejected-open", result == -ENODEV && !state.cvts[1].assigned &&
		      state.pcm_in_use == BIT(0) && !stream.stripe && !p->cvt_nid &&
		      !p->mux_idx && !records[1].stream->nid && !hw.routing &&
		      !hw.writes && !hw.reads);
		reconnect(p, 0);
		check("stale-eld", !p->setup && !hw.frames && !hw.writes &&
		      state.pcm_in_use == BIT(0) && state.pcm_bitmap == 3);
		state.cvts[1] = saved;
		check("retry", !open_pcm() && state.pcm_in_use == 3 && p->cvt_nid == 3 &&
		      p->mux_idx == 1 && state.cvts[1].assigned);
		close_pcm();
	}
	struct hdmi_spec_per_pin *p = reset(TGL, 0);
	state.cvts[1].assigned = true;
	check("busy", open_pcm() == -EBUSY && !hw.routing && !hw.reads && !hw.writes);
	state.cvts[1].assigned = false;
	hdmi_detach_hda_pcm(&state, p);
	check("unbound", !open_pcm() && hw.no_pin == 1 && !hw.writes &&
	      !snd_hda_hdmi_generic_pcm_prepare(records[1].stream, &card, 4, 0x11, &stream) &&
	      hw.no_pin == 2 && !hw.reads && !hw.writes && hw.format == 0x11);
	close_pcm();
}

static void test_caps(void)
{
	for (int mode = 0; mode < 6; ++mode) {
		struct hdmi_spec_per_pin *p = reset(TGL, PIN_OUT);
		unsigned int max = 2, rates = SNDRV_PCM_RATE_48000, bits = 24;
		u64 formats = SNDRV_PCM_FMTBIT_S16_LE | SNDRV_PCM_FMTBIT_S32_LE;
		if (mode == 1) {
			state.slots[1].channels_beyond_eld = 6;
			max = 6;
			p->sink_eld.info.sad[0].sample_bits = 0;
			bits = 16;
			formats = SNDRV_PCM_FMTBIT_S16_LE;
		} else if (mode == 2) {
			static_hdmi_pcm = true;
			max = 8;
			rates = state.cvts[1].rates;
		} else if (mode >= 3) {
			p->sink_eld.info.sad[0].format = AUDIO_CODING_TYPE_EAC3 + mode - 3;
			p->sink_eld.info.sad[0].rates |= SNDRV_PCM_RATE_44100;
			rates |= SNDRV_PCM_RATE_176400 | SNDRV_PCM_RATE_192000;
			max = mode == 3 ? 2 : 8;
			bits = 16;
			formats = SNDRV_PCM_FMTBIT_S16_LE;
		}
		check("capabilities", !open_pcm() && runtime.hw.channels_min == 2 &&
		      runtime.hw.channels_max == max && runtime.hw.rates == rates &&
		      runtime.hw.formats == formats && records[1].stream->maxbps == bits &&
		      stream.stripe && !hw.writes);
		close_pcm();
	}
}

static void test_playback(unsigned int id, bool silent)
{
	struct hdmi_spec_per_pin *p = reset(id, 0x20);
	const unsigned int formats[] = { 0x11, 0x17, 0x9811, 0x9817, 0x11 };
	bool kae = silent && id == ADLP;

	p->sink_eld.info.sad[0].channels = 8;
	p->sink_eld.info.sad[0].rates |= SNDRV_PCM_RATE_192000;
	if (silent) {
		p->silent_stream = state.cvts[1].silent_stream = true;
		p->cvt_nid = 3;
		p->mux_idx = 1;
	}
	check("playback", !open_pcm() && hw.ctl == 0x60 && hw.writes == 1 && hw.recovered == 1);
	for (size_t i = 0; i < ARRAY_SIZE(formats); ++i) {
		unsigned int fmt = formats[i];
		bool hbr = fmt == 0x9817;
		unsigned int ctl = hbr ? 0x63 : 0x60;
		runtime.rate = fmt & AC_FMT_TYPE_NON_PCM ? 192000 : 48000;
		runtime.channels = (fmt & AC_FMT_CHAN_MASK) + 1;
		hw.non_pcm = !!(fmt & AC_FMT_TYPE_NON_PCM);
		hw.ctl &= ~PIN_OUT;
		int rc = snd_hda_hdmi_generic_pcm_prepare(records[1].stream, &card, 4, fmt, &stream);
		check("playback", rc == 0 && hw.ctl == ctl && hw.digital == (0xa0U | hbr) &&
		      hw.format == fmt && hw.stream_tag == 4 && hw.sync_rate == runtime.rate &&
		      p->setup && p->non_pcm == hw.non_pcm && p->channels == (int)runtime.channels &&
		      hw.disabled == (i + 1) * kae && hw.enabled == hw.disabled &&
		      hw.waits == 2 * hw.enabled && !hw.wrong_entry);
		unsigned int before = hw.writes;
		reconnect(p, ctl & ~PIN_OUT);
		check("mode-change", hw.ctl == ctl && hw.writes == before + 1 &&
		      hw.format == fmt && hw.digital == (0xa0U | hbr) &&
		      p->setup && p->pcm_idx == 1 && p->cvt_nid == 3 && p->mux_idx == 1 &&
		      p->non_pcm == hw.non_pcm && !hw.wrong_entry);
	}
	hw.no_hbr = true;
	check("unsupported-hbr", snd_hda_hdmi_generic_pcm_prepare(records[1].stream, &card,
	      4, 0x9817, &stream) == -EINVAL && hw.format == 0x11 && hw.disabled == hw.enabled);
	close_pcm();
	unsigned int before = hw.writes;
	reconnect(p, 0);
	check("idle", !p->setup && hw.writes == before && !hw.ctl);
}

/* Primary device. An undisturbed stream must not acquire a new pin write.
 * Only the real prepare call may reselect HBR when both bits were lost.
 */
static void test_transport(unsigned int id, unsigned int coding, bool family44)
{
	struct hdmi_spec_per_pin *p = reset(id, 0x43);
	struct hda_pcm_stream *h = records[1].stream;
	unsigned int format = family44 ? 0xd817 : 0x9817;

	p->dev_id = hw.expected = 0;
	state.pins[0].dev_id = 1;
	p->sink_eld.info.sad[0].format = coding;
	p->sink_eld.info.sad[0].rates = family44 ? SNDRV_PCM_RATE_44100 : SNDRV_PCM_RATE_48000;
	check("transport", !open_pcm() && runtime.hw.channels_max == 8 &&
	      (runtime.hw.rates & (family44 ? SNDRV_PCM_RATE_176400 : SNDRV_PCM_RATE_192000)));
	runtime.rate = family44 ? 176400 : 192000;
	runtime.channels = 8;
	hw.non_pcm = true;
	int rc = snd_hda_hdmi_generic_pcm_prepare(h, &card, 4, format, &stream);
	check("healthy", !rc && hw.format == format && hw.stream_tag == 4 &&
	      hw.digital == 0xa1 && hw.sync_rate == runtime.rate &&
	      !hw.writes && !hw.waits && !hw.wrong_entry && !hw.verify_entry);
	reconnect(p, 0x43);
	check("healthy", !hw.writes && !hw.waits && !hw.recovered && !hw.wrong_entry &&
	      !hw.verify_entry && hw.ctl == 0x43);
	reconnect(p, 0);
	check("reset", hw.writes == 1 && hw.ctl == PIN_OUT && hw.digital == 0xa1 &&
	      hw.format == format && !hw.wrong_entry);
	rc = snd_hda_hdmi_generic_pcm_prepare(h, &card, 4, format, &stream);
	check("reprepare", !rc && hw.ctl == 0x43 && hw.digital == 0xa1 && hw.format == format &&
	      hw.stream_tag == 4 && hw.sync_rate == runtime.rate && !hw.waits && !hw.wrong_entry);
	close_pcm();
}

int main(void)
{
	test_models();
	test_faults(TGL);
	test_faults(ADLP);
	test_open();
	test_caps();
	test_playback(TGL, false);
	test_playback(TGL, true);
	test_playback(ADLP, false);
	test_playback(ADLP, true);
	for (int k = 0; k < 2; ++k) {
		unsigned int id = k ? ADLP : TGL;
		test_transport(id, AUDIO_CODING_TYPE_DTS_HD, false);
		test_transport(id, AUDIO_CODING_TYPE_DTS_HD, true);
		test_transport(id, AUDIO_CODING_TYPE_MLP, false);
		test_transport(id, AUDIO_CODING_TYPE_MLP, true);
	}
	printf("Checks %u\n", checks);
	return !!failures;
}
