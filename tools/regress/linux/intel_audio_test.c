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

typedef uint8_t u8;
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
	AC_VERB_GET_STREAM_FORMAT, AC_VERB_GET_CVT_CHAN_COUNT,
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
#include <pcm.inc>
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
	bool setup, non_pcm, silent_stream, chmap_set, output_held;
	u8 held_ctl;
};
struct hdmi_spec {
	hda_nid_t vendor_nid;
	const int *port_map;
	int port_num, dev_num;
	int pcm_used, pcm_lock, num_pins, num_cvts, silent_stream_type;
	bool static_pcm_mapping, intel_hsw_fixup, dyn_pin_out;
	unsigned long pcm_in_use, pcm_bitmap;
	struct hdmi_pcm slots[2];
	struct hdmi_spec_per_pin pins[2];
	struct hdmi_spec_per_cvt cvts[2];
	struct {
		void (*pin_cvt_fixup)(struct hda_codec *, struct hdmi_spec_per_pin *, hda_nid_t);
		int (*pin_hbr_setup)(struct hda_codec *, hda_nid_t, int, bool);
		void (*silent_stream)(void);
		void (*prepare)(struct hda_codec *, struct hdmi_spec_per_pin *);
		void (*before_open)(struct hda_codec *);
		void (*before_layout)(struct hda_codec *, struct hdmi_spec_per_pin *, unsigned int);
		void (*look)(struct hda_codec *, struct hdmi_spec_per_pin *);
		int (*setup_stream)(struct hda_codec *, hda_nid_t, hda_nid_t, int, u32, int);
	} ops;
};
struct hda_codec {
	struct hdmi_spec *spec;
	struct { unsigned int vendor_id; } core;
	int dp_mst, display_power_control, depop_delay, auto_runtime_pm;
};

static struct hdmi_spec state;
static struct hda_codec card = { .spec = &state };
static struct snd_pcm_runtime runtime;
static struct snd_pcm_substream stream = { .runtime = &runtime };
static struct snd_pcm pcm = { .streams = { { &stream } } };
static struct hda_pcm records[2];
static bool static_hdmi_pcm;

enum ept_fault {
	OK, RESELECT, BAD_SELECTION, LOST_SELECTION, BAD_ENTRY_READ, BAD_ENTRY_CONFIRM,
	BAD_PIN_READ, INVALID_PIN, BAD_PIN_WRITE, LOST_PIN_WRITE, BAD_PIN_CONFIRM, OTHER_BIT
};
static struct {
	unsigned int ctl, digital, reads, writes, warnings, recovered, frames, routing, sync_rate;
	unsigned int stream_tag, format, waits, disabled, enabled, no_pin;
	bool selection_failed, stale_entry, write_error, dropped, no_hbr, non_pcm, wrong_entry;
	int selected, expected, fail_read, verify_entry;
	enum ept_fault fault;
	bool ept, invalid_write, single_entry;
	unsigned int other_ctl;
	unsigned int probes, selects, pin_reads, streams, cleanups, digital_writes;
	hda_nid_t cleaned;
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
#define intel_haswell_enable_all_pins(...) ((void)0)
#define intel_haswell_fixup_enable_dp12(...) ((void)0)
#define i915_set_silent_stream NULL
#define parse_intel_hdmi(c) 0
#define snd_parse_eld(...) 0
#define snd_show_eld(...) ((void)0)
#define snd_ctl_notify(...) ((void)0)
#define pin_idx_to_pcm_jack(...) NULL
#define snd_jack_report(...) ((void)0)
#define schedule_delayed_work(...) ((void)hw.waits++)
#define cancel_delayed_work(...) ((void)0)
#define __snd_hda_codec_cleanup_stream(...) ((void)0)
#define codec_has_acomp(c) true
#define snd_hdac_sync_audio_rate(c, nid, dev, hz) ((void)(hw.sync_rate = (hz)))
#define pin_id_to_pin_index snd_hda_hdmi_pin_id_to_pin_index
#define haswell_verify_D0(...) ((void)(hw.ept = false))
#define intel_verify_pin_cvt_connect(...) ((void)0)
#define intel_not_share_assigned_cvt(...) ((void)0)
#define intel_not_share_assigned_cvt_nid(...) ((void)hw.no_pin++)
#define silent_stream_set_kae(c, p, on) ((void)((on) ? hw.enabled++ : hw.disabled++))
#define usleep_range(...) ((void)hw.waits++)
/* No port here is behind a converter: converter_layout_test.c has those */
#define snd_hdac_acomp_hold_output(...) no_converter()
static inline int no_converter(void) { return -ENODEV; }
static const bool __attribute__((unused)) converter_layout_hold = true;
static void __attribute__((unused)) tgl_before_open(struct hda_codec *codec) { }
static void __attribute__((unused)) tgl_look(struct hda_codec *codec, struct hdmi_spec_per_pin *p) { }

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
	hw.streams++;
	hw.ept = false;
	hw.stream_tag = tag;
	hw.format = format;
}

static void snd_hda_codec_cleanup_stream(struct hda_codec *codec, hda_nid_t nid)
{
	/* Cleanup can leave the converter values latched until the next prepare. */
	hw.cleaned = nid;
	hw.cleanups++;
}

static unsigned int snd_hda_query_pin_caps(struct hda_codec *codec, hda_nid_t nid)
{
	/* Inject faults here, after fixup and the audio infoframe, not at open. */
	hw.ept = true;
	hw.probes = hw.selects = hw.pin_reads = 0;
	if (hw.fault == RESELECT || hw.fault == BAD_SELECTION ||
	    hw.fault == LOST_SELECTION || hw.fault == BAD_ENTRY_CONFIRM)
		hw.selected = hw.expected ^ 1;
	return hw.no_hbr ? 0 : AC_PINCAP_HBR;
}

static inline unsigned int snd_hda_get_num_devices(struct hda_codec *codec, hda_nid_t nid)
{
	return hw.single_entry ? 0 : 1; /* AC_PAR_DEVLIST_LEN counts from 0. */
}

/* Verbs reach the entry that is selected, if the port has more than one. */
static bool other_entry(void)
{
	return !hw.single_entry && hw.selected != hw.expected;
}

static int snd_hda_set_dev_select(struct hda_codec *codec, int nid, int dev)
{
	if (hw.single_entry)
		return 0; /* As in the kernel, without a verb. */
	if (hw.ept) {
		hw.selects++;
		if (hw.fault == BAD_SELECTION)
			return -EINVAL;
		if (hw.fault == LOST_SELECTION)
			return 0;
	}
	if (hw.selection_failed)
		return -EIO;
	if (!hw.stale_entry)
		hw.selected = dev;
	return 0;
}

static inline int snd_hda_get_dev_select(struct hda_codec *codec, hda_nid_t nid)
{
	if (hw.ept) {
		hw.probes++;
		if (hw.fault == BAD_ENTRY_READ || (hw.selects && hw.fault == BAD_ENTRY_CONFIRM))
			return -1;
		if (!hw.selects)
			return hw.selected; /* Initial lookup instead of setting the entry. */
	}
	hw.verify_entry++;
	return hw.selected;
}

static unsigned int snd_hda_codec_read(struct hda_codec *codec, int nid, int flags,
				       int verb, int value)
{
	if (verb == AC_VERB_GET_DIGI_CONVERT_1)
		return hw.digital << 16;
	if (verb == AC_VERB_GET_STREAM_FORMAT)
		return hw.format;
	if (verb == AC_VERB_GET_CVT_CHAN_COUNT)
		return hw.format & AC_FMT_CHAN_MASK;
	if (verb != AC_VERB_GET_PIN_WIDGET_CONTROL)
		abort();
	if (other_entry() || nid != 5)
		hw.wrong_entry = true;
	hw.reads++;
	if (hw.ept) {
		hw.pin_reads++;
		if (other_entry())
			return hw.other_ctl;
		if (hw.pin_reads == 1 && hw.fault == INVALID_PIN)
			return 0x100;
		if ((hw.pin_reads == 1 && hw.fault == BAD_PIN_READ) ||
		    (hw.pin_reads == 2 && hw.fault == BAD_PIN_CONFIRM))
			return ~0U;
		if (hw.pin_reads == 2 && hw.fault == OTHER_BIT)
			return hw.ctl ^ 0x20;
	}
	return hw.reads == (unsigned int)hw.fail_read ? ~0U : hw.ctl;
}

static int snd_hda_codec_write(struct hda_codec *codec, int nid, int flags,
			       int verb, unsigned int value)
{
	if (verb == AC_VERB_SET_DIGI_CONVERT_3) {
		hw.digital_writes++;
		hw.digital = value;
		return 0;
	}
	if (verb == AC_VERB_SET_STRIPE_CONTROL)
		return 0;
	if (verb != AC_VERB_SET_PIN_WIDGET_CONTROL)
		abort();
	if (other_entry() || nid != 5)
		hw.wrong_entry = true;
	hw.writes++;
	if (hw.ept && value > 0xff) {
		hw.invalid_write = true;
		return -EINVAL;
	}
	if (hw.ept && other_entry()) {
		hw.other_ctl = value;
		return 0;
	}
	if (hw.ept && hw.fault == BAD_PIN_WRITE)
		return -ETIMEDOUT;
	if (hw.ept && hw.fault == LOST_PIN_WRITE)
		return 0;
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
	state.ops.pin_hbr_setup = generic_pin_hbr_setup;
	if (intel_hsw_common_init(&card, 2, NULL, 0, 4, true))
		abort();
	if (id == ADLP)
		state.silent_stream_type = SILENT_STREAM_KAE;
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

/* One rate beside those of the ELD (linux-9918), with the channels beyond it or without */
static void test_rate_beyond(void)
{
	const unsigned int known[] = {32000, 44100, 48000, 88200, 96000, 176400, 192000};
	const u32 bits[] = {SNDRV_PCM_RATE_32000, SNDRV_PCM_RATE_44100, SNDRV_PCM_RATE_48000, SNDRV_PCM_RATE_88200,
			    SNDRV_PCM_RATE_96000, SNDRV_PCM_RATE_176400, SNDRV_PCM_RATE_192000};
	/* what every display with sound takes, and its list here */
	const u32 basic = bits[0] | bits[1] | bits[2];
	const u32 all = bits[0] | bits[1] | bits[2] | bits[3] | bits[4] | bits[5] | bits[6];

	for (size_t i = 0; i < ARRAY_SIZE(known); ++i)
		for (int mode = 0; mode < 3; ++mode) {
			u32 has = mode == 1 ? all & ~bits[i] : all;

			reset(TGL, PIN_OUT);
			state.cvts[1].rates = has;
			state.slots[1].channels_beyond_eld = mode == 2 ? 8 : 0;
			set_rate_beyond(&state.slots[1], known[i]);
			check(mode == 1 ? "rate-of-the-converter" : "rate-beyond", !open_pcm() &&
			      runtime.hw.rates == ((basic | (RATE_BEYOND ? bits[i] : 0)) & has) &&
			      runtime.hw.channels_max == (mode == 2 ? 8 : 2) && records[1].stream->maxbps == 24);
			close_pcm();
			set_rate_beyond(&state.slots[1], 0);
			check("rate-beyond-over", !open_pcm() && runtime.hw.rates == (basic & has));
			close_pcm();
		}
	for (unsigned int hz = 0; hz <= 384000; hz += 50) {
		bool is = false;

		for (size_t i = 0; i < ARRAY_SIZE(known); ++i)
			is |= known[i] == hz;
		check("rate-known", RATE_BEYOND == 0 || (rates_beyond(0, hz, ~0U) != 0) == is);
	}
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
	check("unsupported-state", !p->setup && !p->channels && !p->non_pcm);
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

/* Successive sinks reuse the same active pin and ELD. The physical
 * converter may retain its last format even after cleanup and close.
 */
static struct hdmi_spec_per_pin *active_pin(unsigned int id, int dev, bool silent)
{
	struct hdmi_spec_per_pin *p = reset(id, PIN_OUT | 0x20);

	p->dev_id = hw.expected = dev;
	state.pins[0].dev_id = dev ^ 1;
	p->sink_eld.info.sad[0].channels = 8;
	p->sink_eld.info.sad[0].rates = state.cvts[1].rates;
	if (silent) {
		p->silent_stream = state.cvts[1].silent_stream = true;
		p->cvt_nid = 3;
		p->mux_idx = 1;
	}
	return p;
}

static int prepare_pcm(unsigned int format, unsigned int tag)
{
	runtime.channels = 1 + (format & AC_FMT_CHAN_MASK);
	runtime.rate = format == 0xd817 ? 176400 : (format & 0x1800) ? 192000 : 48000;
	hw.non_pcm = !!(format & AC_FMT_TYPE_NON_PCM);
	return snd_hda_hdmi_generic_pcm_prepare(records[1].stream, &card, tag, format, &stream);
}

static void release_pcm(void)
{
	unsigned int cleanups = hw.cleanups;

	check("cleanup", !snd_hda_hdmi_generic_pcm_cleanup(records[1].stream, &card, &stream) &&
	      hw.cleaned == 3 && hw.cleanups == cleanups + 1 && state.cvts[1].assigned);
	close_pcm();
}

static void test_reopen(unsigned int id, int dev)
{
	/* PCM, AC-3, E-AC-3, TrueHD, PCM, eight-channel PCM, PCM, HBR 44.1 family, PCM. */
	const unsigned int formats[] = {
		0x11, 0x8011, 0x9811, 0x9817, 0x11, 0x17, 0x11, 0xd817, 0x11
	};
	struct hdmi_spec_per_pin *p = active_pin(id, dev, false);
	bool affected = id == TGL || id == ADLP;
	bool previous = false;

	for (size_t i = 0; i < ARRAY_SIZE(formats); i++) {
		unsigned int fmt = formats[i], tag = 2 + i;
		bool hbr = fmt == 0x9817 || fmt == 0xd817;
		unsigned int writes = hw.writes;
		unsigned int ctl = hbr ? 0x63 : 0x60;

		check("reopen", !open_pcm() && state.cvts[1].assigned && p->cvt_nid == 3 &&
		      !p->setup && runtime.hw.rates == state.cvts[1].rates &&
		      runtime.hw.channels_max == 8 && hw.writes == writes);
		/* snd_pcm_hw_params prepares the stream. Kodi may prepare it again. */
		for (int pass = 0; pass < 2; pass++) {
			bool change = hbr != previous;
			int rc = prepare_pcm(fmt, tag);

			check("reopen", !rc && hw.ctl == ctl && hw.writes == writes + change &&
			      hw.digital == (0xa0U | hbr) && hw.format == fmt && hw.stream_tag == tag &&
			      hw.sync_rate == runtime.rate && p->setup && p->non_pcm == hw.non_pcm &&
			      p->channels == (int)runtime.channels && !hw.wrong_entry && !hw.waits &&
			      !hw.recovered && hw.frames == 2 * i + pass + 1 && hw.streams == hw.frames);
			check(affected ? "ept-cost" : "other-ept",
			      hw.selects == (unsigned int)!affected && hw.probes == affected &&
			      hw.pin_reads == 1U + (affected && change) && !hw.verify_entry);
			writes += change;
			previous = hbr;
		}
		release_pcm();
		check("reopen", p->sink_eld.monitor_present && p->sink_eld.eld_valid &&
		      !p->channels && hw.ctl == ctl && hw.writes == writes);
	}
}

static void test_ept_fault(unsigned int id, int dev, bool to_hbr, enum ept_fault fault)
{
	static const char *const cases[] = {
		"ok", "reselect", "select-error", "select-lost", "entry-read", "entry-confirm",
		"pin-read", "pin-invalid", "pin-write", "pin-lost", "pin-confirm", "pin-bits"
	};
	const bool kae = id == ADLP && dev == 1;
	struct hdmi_spec_per_pin *p = active_pin(id, dev, kae);
	unsigned int old = to_hbr ? 0x9811 : 0x9817, next = to_hbr ? 0x9817 : 0x11;
	unsigned int before = to_hbr ? 0x60 : 0x63, after = to_hbr ? 0x63 : 0x60;
	bool applied = fault == RESELECT || fault == BAD_PIN_CONFIRM || fault == OTHER_BIT;
	bool sent = fault == RESELECT || fault >= BAD_PIN_WRITE;
	int expected = fault == RESELECT ? 0 : fault == BAD_SELECTION ? -EINVAL :
		       fault == BAD_PIN_WRITE ? -ETIMEDOUT : -EIO;
	unsigned int written;

	check("source", !open_pcm() && !prepare_pcm(old, 3) && hw.ctl == before);
	release_pcm();
	written = hw.writes;
	check("source", !open_pcm() && !p->setup && hw.ctl == before);
	/* Even an entry with the desired EPT is wrong if it belongs to a sibling. */
	hw.other_ctl = after;
	hw.fault = fault;
	int rc = prepare_pcm(next, 4);
	unsigned int selects = fault == RESELECT || fault == BAD_SELECTION ||
			       fault == LOST_SELECTION || fault == BAD_ENTRY_CONFIRM;
	unsigned int probes = 1 + (selects && fault != BAD_SELECTION);
	check(cases[fault], rc == expected && hw.ctl == (applied ? after : before) &&
	      hw.writes == written + sent && !hw.wrong_entry && !hw.invalid_write &&
	      hw.other_ctl == after && hw.probes == probes && hw.selects == selects &&
	      hw.streams == 1U + !expected && hw.digital_writes == hw.streams &&
	      hw.digital == (0xa0U | (expected ? !to_hbr : to_hbr)) &&
	      hw.stream_tag == (expected ? 3U : 4U) && hw.format == (expected ? old : next));
	check("failed-prepare", p->setup == !expected &&
	      p->channels == (expected ? 0 : (int)runtime.channels) &&
	      p->non_pcm == (!expected && hw.non_pcm) && p->cvt_nid == 3 &&
	      state.cvts[1].assigned && state.pcm_in_use == 3 && records[1].stream->nid == 3 &&
	      hw.enabled == 2U * kae && hw.disabled == hw.enabled && hw.waits == 2 * hw.enabled);

	/* Exercise both a direct retry and closing a failed PCM before reopening. */
	hw.fault = OK;
	hw.wrong_entry = false;
	if (dev && expected) {
		unsigned int pending = hw.ctl;
		release_pcm();
		check("reopen-failed", !open_pcm() && !p->setup && hw.ctl == pending);
	}
	written = hw.writes;
	unsigned int previous = hw.ctl;
	rc = prepare_pcm(next, 5);
	check("ept-retry", !rc && hw.ctl == after && hw.writes == written + (previous != after) &&
	      !hw.wrong_entry && hw.stream_tag == 5 && hw.format == next &&
	      hw.digital == (0xa0U | to_hbr) && p->setup && p->non_pcm == hw.non_pcm &&
	      p->channels == (int)runtime.channels && hw.enabled == 3U * kae &&
	      hw.enabled == hw.disabled && hw.waits == 2 * hw.enabled);
	release_pcm();
}

/* An ELD notification can arrive after a failed prepare, even when
 * the receiver never disconnected. Preserve routing for a retry, but
 * never advertise the rejected format as a running stream.
 */
static void test_pending(unsigned int id, bool to_hbr, int path)
{
	struct hdmi_spec_per_pin *p = active_pin(id, path & 1, false);
	unsigned int old = to_hbr ? 0x11 : 0x9817, next = to_hbr ? 0x9817 : 0x11;
	struct hdmi_eld valid = p->sink_eld, gone = {0};

	check("pending-source", !open_pcm() && !prepare_pcm(old, 3));
	release_pcm();
	check("pending-source", !open_pcm());
	hw.fault = LOST_PIN_WRITE;
	int rc = prepare_pcm(next, 4);
	hw.fault = OK;
	hw.ept = false;
	unsigned int frames = hw.frames;
	check("pending-state", rc == -EIO && !p->setup && !p->channels && !p->non_pcm);

	update_eld(&card, p, &valid, 0);
	check("failed-eld", !p->setup && !p->channels && !p->non_pcm && hw.frames == frames);
	reconnect(p, hw.ctl);
	check("failed-attach", !p->setup && !p->channels && !p->non_pcm && hw.frames == frames &&
	      p->pcm == &state.slots[1] && p->cvt_nid == 3 && p->mux_idx == 1 &&
	      state.pcm_in_use == 3 && state.cvts[1].assigned);

	if (path == 0) {
		check("retry-active", !prepare_pcm(next, 5) && p->setup);
		frames = hw.frames;
		update_eld(&card, p, &valid, 0);
		check("retry-active", p->setup && hw.frames == frames + 1 && hw.format == next);
	} else if (path == 1) {
		release_pcm();
		check("slot-close", !pcm_failed(&state.slots[1]));
		check("slot-reopen", !open_pcm() && !p->setup);
		check("slot-reopen", !prepare_pcm(next, 5) && p->setup && hw.format == next);
	} else {
		update_eld(&card, p, &gone, 0);
		check("detached-retry", !p->pcm && !prepare_pcm(old, 5) && hw.format == old);
		update_eld(&card, p, &valid, 0);
		check("detached-retry", p->setup && p->pcm_idx == 1 && p->cvt_nid == 3 &&
		      p->channels == (int)runtime.channels && p->non_pcm == hw.non_pcm);
	}
	release_pcm();
}

/* The port had a DisplayPort hub and now has a single display. Selection does
 * nothing there, and the last entry of the hub is still the one reported.
 */
static void test_single_entry(unsigned int id)
{
	const unsigned int formats[] = { 0x11, 0x9817, 0x11 };
	struct hdmi_spec_per_pin *p = active_pin(id, 0, false);

	hw.single_entry = true;
	hw.selected = 1;
	check("single-prepare", !open_pcm());
	for (size_t i = 0; i < ARRAY_SIZE(formats); i++) {
		unsigned int fmt = formats[i], ctl = fmt == 0x9817 ? 0x63 : 0x60;

		check("single-prepare", !prepare_pcm(fmt, 4) && p->setup && hw.ctl == ctl &&
		      hw.format == fmt && hw.digital == (0xa0U | (fmt == 0x9817)) && !hw.wrong_entry);
		reconnect(p, ctl & ~PIN_OUT);
		check("single-restore", hw.ctl == ctl && hw.recovered == i + 1 && !hw.wrong_entry);
		hw.ctl |= PIN_OUT; /* Do not let one check depend on the other. */
	}
	release_pcm();
}

int main(void)
{
	test_models();
	for (size_t i = 0; i < ARRAY_SIZE(models); i++)
		for (int dev = 0; dev < 2; dev++)
			test_reopen(models[i], dev);
	for (int dev = 0; dev < 2; dev++)
		for (int direction = 0; direction < 2; direction++)
			for (enum ept_fault f = RESELECT; f <= OTHER_BIT; f++) {
				test_ept_fault(TGL, dev, direction, f);
				test_ept_fault(ADLP, dev, direction, f);
			}
	for (int path = 0; path < 3; path++)
		for (int direction = 0; direction < 2; direction++) {
			test_pending(TGL, direction, path);
			test_pending(ADLP, direction, path);
		}
	test_faults(TGL);
	test_faults(ADLP);
	test_single_entry(TGL);
	test_single_entry(ADLP);
	test_open();
	test_caps();
	test_rate_beyond();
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
