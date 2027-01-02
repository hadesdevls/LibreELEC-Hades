// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The slot of the HDR metadata over HDMI on i915 and xe (hdmi_hdr_slot.py): the functions of the driver, cut out of its
// source, over registers that are an array. What stands in for the rest of DRM is here: a mode is its two VICs, its
// flags and its clock; the bytes, the slots and their bits come from the kernel's own headers and functions.
//
// Lines that start with "= " are the reads and writes of every configuration with the choice as it comes:
// hdmi_hdr_slot.py compares them with those of the source without the patch.
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef u8 __u8;
typedef u16 __u16;
typedef u32 __u32;
struct device;

#define EXPORT_SYMBOL(x)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define BIT(n) (1u << (n))
#define REG_BIT(n) (1u << (n))
#define __packed __attribute__((packed))
#define BUILD_BUG_ON(c) _Static_assert(!(c), #c)
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))
#define READ_ONCE(x) (x)
#define GENMASK(h, l) ((~0u << (l)) & (~0u >> (31 - (h))))
#define min(a, b) ((a) < (b) ? (a) : (b))
#define fallthrough __attribute__((__fallthrough__))
static int warned, checks, failed;
/* (what is wrong once is wrong in each of thousands of configurations: enough is said of it) */
static void enough(void)
{
	if (failed < 40)
		return;
	printf("checks %d failed %d\n", checks, failed);
	exit(0);
}
#define drm_WARN_ON(d, c) ({ bool w_ = (c); (void)(d); if (w_) warned++; w_; })
#define WARN_ON(c) drm_WARN_ON(0, c)
#define WARN(c, ...) drm_WARN_ON(0, c)
#define MISSING_CASE(x) (warned++)
#define dev_printk(...) ((void)0)
#define drm_dbg_kms(d, ...) ((void)(d))
#define drm_info_once(d, ...) ((void)(d))
#define drm_err(d, ...) ((void)(d), warned++)
#define drm_warn_ratelimited(d, ...) ((void)(d), warned++)
#define intel_hdmi_log_infoframe(...) ((void)0)
#define intel_hdmi_empty_vsif_log(...) ((void)0)
#define DP_SDP_AUDIO_INFOFRAME_HB2 0x1b
struct dp_sdp_header { u8 HB0, HB1, HB2, HB3; } __packed;
struct dp_sdp { struct dp_sdp_header sdp_header; u8 db[32]; } __packed;

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#pragma GCC diagnostic ignored "-Wpointer-sign"
#include "video.c"
#pragma GCC diagnostic pop
#include "intel_hdr10plus.h"
#include "intel_hdmi_vsif.h"
#include "intel_hdmi_gmp_hdr.h"

typedef struct { u32 reg; } intel_reg_t;
#define _MMIO(r) ((intel_reg_t){ (r) })
#define INVALID_MMIO_REG _MMIO(0)
#define _MMIO_TRANS2(d, t, r) _MMIO((r) + (t) * 0x1000)
#include "regs.inc"

#define HDMI_PACKET_TYPE_GENERAL_CONTROL 0x03
#define HDMI_PACKET_TYPE_GAMUT_METADATA 0x0a
#define DP_SDP_VSC 0x07
#define DP_SDP_PPS 0x10
#define DP_SDP_ADAPTIVE_SYNC 0x22
enum { INTEL_OUTPUT_HDMI, INTEL_OUTPUT_DP };
enum { INTEL_OUTPUT_FORMAT_RGB, INTEL_OUTPUT_FORMAT_YCBCR420, INTEL_OUTPUT_FORMAT_YCBCR444 };
enum transcoder { TRANSCODER_A };
#define DRM_MODE_FLAG_3D_MASK (0x1f << 14)
#define DRM_MODE_FLAG_3D_FRAME_PACKING (1 << 14)
#define HAS_DDI(d) ((void)(d), true)

struct drm_display_mode { int cta, hdmi, flags, clock; };
struct drm_display_info {
	bool has_hdmi_infoframe;
	const u8 *vics;
	int vics_len;
	struct { struct { bool supported; } scdc; } hdmi;
};
struct drm_connector { struct drm_display_info display_info; };
struct drm_property_blob { const void *data; size_t length; };
struct drm_connector_state { struct drm_connector *connector; struct drm_property_blob *hdr_output_metadata, *hdr10plus_vsif; };
struct intel_digital_connector_state {
	struct drm_connector_state base;
	bool dv_lab_standard, dv_lab_low_latency, dv_lab_hdmi14b, dv_lab_avi_bt2020;
};
struct intel_connector { struct drm_connector base; bool hdr10plus_sink; u8 hdr10plus_sink_version; } con;
struct intel_display { int ver; void *drm; struct { bool dgfx; } platform; struct { bool hdmi_hdr_gmp; } params; } dev;
struct intel_crtc_state;
struct intel_encoder { struct { void *dev; } base; } enc;
struct intel_digital_port {
	void (*write_infoframe)(struct intel_encoder *, const struct intel_crtc_state *, unsigned int, const void *, ssize_t);
	void (*read_infoframe)(struct intel_encoder *, const struct intel_crtc_state *, unsigned int, void *, ssize_t);
	u32 (*infoframes_enabled)(struct intel_encoder *, const struct intel_crtc_state *);
} port;
struct drm_crtc { int dummy; } crtc;
struct intel_crtc_state {
	struct { struct drm_crtc *crtc; struct intel_atomic_state *state; } uapi;
	struct { struct drm_display_mode adjusted_mode; bool active; } hw;
	enum transcoder cpu_transcoder;
	int output, output_format;
	bool has_infoframe, has_psr, has_panel_replay, limited_color_range;
	bool dv_lab_hdr10t, hdmi_vsif_decided, hdmi_vsif_dropped;
	u8 hdmi_drm_dip;
	struct {
		u32 enable, gcp;
		union hdmi_infoframe avi, spd, hdmi, drm;
		u8 hdr10plus[DRM_HDR10PLUS_INFOFRAME_SIZE];
	} infoframes;
};
struct intel_atomic_state { const struct intel_crtc_state *old; struct { bool allow_modeset; } base; };

#define to_intel_display(x) ((void)(x), &dev)
#define enc_to_dig_port(e) ((void)(e), &port)
#define to_intel_connector(c) ((struct intel_connector *)(c))
#define to_intel_digital_connector_state(s) ((const struct intel_digital_connector_state *)(s))
#define to_intel_crtc(c) (c)
#define to_intel_atomic_state(s) (s)
#define intel_atomic_get_old_crtc_state(s, c) ((void)(c), (s)->old)
#define DISPLAY_VER(d) ((d)->ver)
#define IS_DISPLAY_VER(d, a, b) ((d)->ver >= (a) && (d)->ver <= (b))
#define HAS_AS_SDP(d) ((d)->ver >= 13)
#define HAS_DSC(d) ((d)->ver >= 11)
#define intel_crtc_has_type(s, t) ((s)->output == (t))
#define g4x_infoframe_enable(t) ((void)(t), 0u)
#define intel_hdmi_set_gcp_infoframe(e, s, c) ((void)(c), false)
#define assert_hdmi_transcoder_func_disabled(d, t) ((void)(d))
#define drm_mode_equal(a, b) (!memcmp(a, b, sizeof(*(a))))
#define drm_match_cea_mode(m) ((m)->cta)

/* ---- DRM's helpers */
static int drm_hdmi_vendor_infoframe_from_display_mode(struct hdmi_vendor_infoframe *f, const struct drm_connector *c,
						       const struct drm_display_mode *m)
{
	if (!c->display_info.has_hdmi_infoframe)
		return -EINVAL;
	hdmi_vendor_infoframe_init(f);
	f->vic = m->flags & DRM_MODE_FLAG_3D_MASK ? 0 : m->hdmi;
	f->s3d_struct = m->flags & DRM_MODE_FLAG_3D_MASK ? HDMI_3D_STRUCTURE_FRAME_PACKING : HDMI_3D_STRUCTURE_INVALID;
	return 0;
}

static int drm_hdmi_avi_infoframe_from_display_mode(struct hdmi_avi_infoframe *f, const struct drm_connector *c,
						    const struct drm_display_mode *m)
{
	(void)c;
	hdmi_avi_infoframe_init(f);
	f->video_code = m->hdmi && !(m->flags & DRM_MODE_FLAG_3D_MASK) ? 0 : m->cta;
	return 0;
}

static int drm_hdmi_infoframe_set_hdr_metadata(struct hdmi_drm_infoframe *f, const struct drm_connector_state *s)
{
	const u8 *b = s->hdr_output_metadata->data;

	hdmi_drm_infoframe_init(f);
	f->eotf = 2;
	f->display_primaries[0].x = 1000 + b[0];
	f->max_cll = 700 + b[0];
	f->max_fall = 300;
	return 0;
}
#define drm_hdmi_avi_infoframe_colorimetry(f, s) ((void)0)
#define drm_hdmi_avi_infoframe_quant_range(f, c, m, r) ((void)0)
#define drm_hdmi_avi_infoframe_content_type(f, s) ((void)0)
/* the tunnel of Dolby Vision, and HDR as its YCbCr 4:2:2: what they put in the AVI and in the vendor InfoFrame */
#define drm_dvbridge_avi_vic(v) (v)
static void drm_dvbridge_tunnel_avi(struct hdmi_avi_infoframe *f, u8 vic) { f->video_code = vic; }
#define drm_dvbridge_tunnel_avi_bt2020(f) ((void)0)
#define drm_dvbridge_ll_avi(f) ((void)0)
#define drm_dvbridge_hdr10t_avi(f) ((void)0)
#define drm_dvbridge_hdmi14b_avi(f, v) ((void)0)
#define drm_dvbridge_tunnel_vsif(f) hdmi_dolby_vendor_infoframe_init(f)
#define drm_dvbridge_ll_vsif(f) ((void)0)
#define drm_dvbridge_tunnel_hdmi14b_vsif(f, v) ((void)(f))
#define hdmi_dolby_hdmi14b_infoframe_check(f) (-1)

static int hdmi_spd_sdi = HDMI_SPD_SDI_DSTB;
static bool hdmi_empty_vsif = true;
static int hdmi_hdr_slot;

/* ---- the registers */
static u32 regs[0x1000];
static bool tracing;
static u32 off_seen; /* the enable bits that a write turned off since the last start */
static int writes;
/* the fewest DIPs that had the HDR metadata at a time, of those of hdmi_hdr_slot 4, since the last start */
static int fewest;
#define REPEATED (VIDEO_DIP_ENABLE_DRM_GLK | VIDEO_DIP_ENABLE_GMP_HSW | VIDEO_DIP_ENABLE_SPD_HSW)

static u32 intel_de_read(struct intel_display *d, intel_reg_t r)
{
	u32 v = regs[(r.reg - 0x60000) / 4];

	(void)d;
	if (tracing)
		printf("= r %05x %08x\n", r.reg, v);
	return v;
}

static void intel_de_write(struct intel_display *d, intel_reg_t r, u32 v)
{
	(void)d;
	writes++;
	if (r.reg == _HSW_VIDEO_DIP_CTL_A)
		off_seen |= regs[(r.reg - 0x60000) / 4] & ~v;
	regs[(r.reg - 0x60000) / 4] = v;
	if (r.reg == _HSW_VIDEO_DIP_CTL_A && __builtin_popcount(v & REPEATED) < fewest)
		fewest = __builtin_popcount(v & REPEATED);
	if (tracing)
		printf("= w %05x %08x\n", r.reg, v);
}
#define intel_de_posting_read(d, r) ((void)intel_de_read(d, r))

#include "cut.inc"

#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); enough(); } } while (0)
#define CTL regs[(_HSW_VIDEO_DIP_CTL_A - 0x60000) / 4]
static const u8 *slot(u32 base) { return (const u8 *)&regs[(base - 0x60000) / 4]; }

/* ---- the modes and the displays */
static const struct drm_display_mode MODES[] = {
	{ 97, 0, 0, 594 },                              /* 2160p60 */
	{ 93, 3, 0, 297 },                              /* 2160p24, with an HDMI VIC */
	{ 32, 0, DRM_MODE_FLAG_3D_FRAME_PACKING, 148 }, /* 1080p24 in 3D */
	{ 32, 0, 0, 74 },                               /* 1080p24 */
	{ 0, 0, 0, 241 },                               /* a mode that no CTA VIC names */
};
enum { M_60, M_24, M_3D, M_1080, M_PC, MODES_N };
static const u8 ALL_VICS[] = { 32, 93, 97 }, NO_4K24[] = { 32, 97 };
enum { SINK_PLAIN, SINK_PLUS, SINK_NO_VIC, SINK_OLD, SINK_NO_VSI, SINKS_N };

static void sink(int which)
{
	con = (struct intel_connector){ .base.display_info = { which != SINK_NO_VSI, ALL_VICS, 3, { { which != SINK_OLD } } } };
	if (which == SINK_PLUS) {
		con.hdr10plus_sink = true;
		con.hdr10plus_sink_version = 1;
	}
	if (which == SINK_NO_VIC) {
		con.base.display_info.vics = NO_4K24;
		con.base.display_info.vics_len = 2;
	}
}

static void start(int ver)
{
	size_t i;

	dev.ver = ver;
	for (i = 0; i < ARRAY_SIZE(regs); i++)
		regs[i] = 0xa5000000 | i; /* what a slot held before */
	CTL = VDIP_ENABLE_PPS;
	port.write_infoframe = hsw_write_infoframe;
	port.read_infoframe = hsw_read_infoframe;
	port.infoframes_enabled = hsw_infoframes_enabled;
	warned = 0;
}

enum { SDR, HDR, PLUS, DV, HDR_TUNNEL, WHAT_N };

/* a configuration, after the one on the screen (old) */
static bool compute(struct intel_crtc_state *s, const struct intel_crtc_state *old, int mode, int what, u8 scene)
{
	static u8 hdr_byte, plus_bytes[DRM_HDR10PLUS_VSIF_SIZE] = { 0x8b, 0x84, 0x90, 0x40, 1, 2, 3 };
	static struct drm_property_blob hdr = { &hdr_byte, 1 }, plus = { plus_bytes, sizeof(plus_bytes) };
	static struct intel_atomic_state state;
	struct intel_digital_connector_state cs = { { &con.base, what == SDR || what == DV ? NULL : &hdr, what == PLUS ? &plus : NULL },
						    what == DV || what == HDR_TUNNEL };
	bool ok;

	hdr_byte = scene;
	plus_bytes[6] = scene;
	state = (struct intel_atomic_state){ old, { true } };
	memset(s, 0, sizeof(*s));
	s->uapi.crtc = &crtc;
	s->uapi.state = &state;
	s->hw.adjusted_mode = MODES[mode];
	s->hw.active = true;
	s->output = INTEL_OUTPUT_HDMI;
	s->has_infoframe = true;
	s->dv_lab_hdr10t = what == HDR_TUNNEL;
#if WITH_SLOT
	intel_hdmi_choose_drm_dip(s, &cs.base);
#endif
	ok = intel_hdmi_compute_avi_infoframe(&enc, s, &cs.base) && intel_hdmi_compute_spd_infoframe(&enc, s, &cs.base) &&
	     intel_hdmi_compute_hdmi_infoframe(&enc, s, &cs.base) && intel_hdmi_compute_drm_infoframe(&enc, s, &cs.base);
	s->uapi.state = NULL;
	return ok;
}

/* what the driver compares: one that differs in the first three needs its mode set again */
static bool same_but_hdr(const struct intel_crtc_state *a, const struct intel_crtc_state *b)
{
	return a->infoframes.enable == b->infoframes.enable &&
	       !memcmp(&a->infoframes.avi, &b->infoframes.avi, sizeof(a->infoframes.avi)) &&
	       !memcmp(&a->infoframes.spd, &b->infoframes.spd, sizeof(a->infoframes.spd)) &&
	       (!memcmp(&a->infoframes.hdmi, &b->infoframes.hdmi, sizeof(a->infoframes.hdmi)) ||
		intel_hdr10plus_fastset_vendor(a->infoframes.hdr10plus, b->infoframes.hdr10plus));
}

static void modeset(const struct intel_crtc_state *s)
{
	hsw_set_infoframes(&enc, false, s, NULL);
	hsw_set_infoframes(&enc, true, s, NULL);
}

static void readback(const struct intel_crtc_state *s, const char *name)
{
	struct intel_crtc_state r = { .output = s->output, .cpu_transcoder = s->cpu_transcoder };
	const bool was = tracing;

	/* (what reads them is not the same number of reads: that is not what goes out) */
	tracing = false;
	r.infoframes.enable = intel_hdmi_infoframes_enabled(&enc, &r);
	read_back(&enc, &r);
	tracing = was;
	CHECK(r.infoframes.enable == s->infoframes.enable, "%s, version %d: slots read back %x, not %x", name, dev.ver,
	      r.infoframes.enable, s->infoframes.enable);
	CHECK(!memcmp(&r.infoframes.avi, &s->infoframes.avi, sizeof(r.infoframes.avi)), "%s, version %d: another AVI read back", name, dev.ver);
	CHECK(!memcmp(&r.infoframes.spd, &s->infoframes.spd, sizeof(r.infoframes.spd)), "%s, version %d: another SPD read back", name, dev.ver);
	CHECK(!memcmp(&r.infoframes.drm.drm, &s->infoframes.drm.drm, sizeof(r.infoframes.drm.drm)), "%s, version %d: other HDR metadata read back", name, dev.ver);
	CHECK(!memcmp(r.infoframes.hdr10plus, s->infoframes.hdr10plus, sizeof(r.infoframes.hdr10plus)), "%s, version %d: other HDR10+ read back", name, dev.ver);
	CHECK(r.infoframes.hdmi.any.type == s->infoframes.hdmi.any.type &&
	      r.infoframes.hdmi.vendor.hdmi.vic == s->infoframes.hdmi.vendor.hdmi.vic, "%s, version %d: another vendor InfoFrame read back", name, dev.ver);
	CHECK(!warned, "%s, version %d: %d warnings", name, dev.ver, warned);
}

static const int VERSIONS[] = { 9, 10, 11, 12, 13, 14, 20, 30 };

/* with the choice as it comes: every configuration, and a change to every other one, as a commit does it */
static void as_it_comes(void)
{
	int d, empty, a, b;
	size_t v;

	hdmi_hdr_slot = 0;
	for (v = 0; v < ARRAY_SIZE(VERSIONS); v++)
		for (d = 0; d < SINKS_N; d++)
			for (empty = 0; empty < 2; empty++)
				for (a = 0; a < MODES_N * WHAT_N; a++)
					for (b = 0; b < MODES_N * WHAT_N; b++) {
						struct intel_crtc_state from, to;

						/* (every pair of kinds at one mode, and of modes at one kind) */
						if (a % WHAT_N != b % WHAT_N && a / WHAT_N != b / WHAT_N)
							continue;
						sink(d);
						dev.params.hdmi_hdr_gmp = empty; /* (display version 9) */
						hdmi_empty_vsif = !empty;
						start(VERSIONS[v]);
						if (!compute(&from, NULL, a / WHAT_N, a % WHAT_N, 1))
							continue;
						if (!compute(&to, &from, b / WHAT_N, b % WHAT_N, 2))
							continue;
						tracing = true;
						printf("= version %d, display %d, %d, %d to %d\n", VERSIONS[v], d, empty, a, b);
						modeset(&from);
						readback(&from, "as it comes");
						if (a / WHAT_N == b / WHAT_N && same_but_hdr(&from, &to))
							intel_ddi_update_pipe_hdmi(&enc, &to, NULL);
						else
							modeset(&to);
						readback(&to, "as it comes, changed");
						tracing = false;
					}
	hdmi_empty_vsif = true;
	dev.params.hdmi_hdr_gmp = false;
}

#if WITH_SLOT
static const struct { int asked; u32 bit, data; const char *name; } SLOTS[] = {
	{ 0, VIDEO_DIP_ENABLE_DRM_GLK, _GLK_VIDEO_DIP_DRM_DATA_A, "its own" },
	{ 1, VIDEO_DIP_ENABLE_GMP_HSW, _HSW_VIDEO_DIP_GMP_DATA_A, "gamut metadata" },
	{ 2, VIDEO_DIP_ENABLE_SPD_HSW, _HSW_VIDEO_DIP_SPD_DATA_A, "SPD" },
	{ 3, VIDEO_DIP_ENABLE_VS_HSW, _HSW_VIDEO_DIP_VS_DATA_A, "vendor" },
};

static bool holds(int i, u8 scene)
{
	const u8 *b = slot(SLOTS[i].data);

	return (CTL & SLOTS[i].bit) && b[0] == 0x87 && b[1] == 1 && b[2] == 26 && b[3] == 0 && b[4 + 1] == 2 &&
	       b[4 + 3] == ((1000 + scene) & 0xff) && b[4 + 4] == (1000 + scene) >> 8;
}

/* the one slot that has the HDR metadata; 4: its own, the gamut metadata and the SPD one; -1: none; -2: others */
static int where(u8 scene)
{
	int i, at = -1, all = 0;

	for (i = 0; i < 4; i++)
		if (holds(i, scene)) {
			at = at == -1 ? i : -2;
			all |= 1 << i;
		}
	return all == 7 ? 4 : at;
}

static bool in(int w, int i) { return w == i || (w == 4 && i < 3); }
static u32 bits(int w) { return w == 4 ? REPEATED : SLOTS[w < 0 ? 0 : w].bit; }

/* what hades_output tells of it: the EOTF, and each InfoFrame that goes out in a slot of its own */
static void told(const struct intel_crtc_state *s, bool hdr, const char *name)
{
	static const u8 TYPES[] = { HDMI_INFOFRAME_TYPE_AVI, HDMI_INFOFRAME_TYPE_SPD, HDMI_INFOFRAME_TYPE_VENDOR };
	const union hdmi_infoframe *frames[] = { &s->infoframes.avi, &s->infoframes.spd, &s->infoframes.hdmi };
	const int was = warned;
	u8 buf[64];
	size_t i;

	CHECK(hades_output_eotf(s) == (hdr ? 2 : 0), "%s: told EOTF %d", name, hades_output_eotf(s));
	for (i = 0; i < ARRAY_SIZE(TYPES); i++) {
		ssize_t len = 0;
		const bool there = s->infoframes.enable & intel_hdmi_infoframe_enable(TYPES[i]) && frames[i]->any.type == TYPES[i];

		CHECK(!!hades_output_infoframe(s, TYPES[i], frames[i], buf, sizeof(buf), &len) == there, "%s: InfoFrame %02x told or not", name, TYPES[i]);
	}
	CHECK(warned == was, "%s: %d warnings when it is told", name, warned - was);
}

static bool is(int i, u8 type) { return (CTL & SLOTS[i].bit) && slot(SLOTS[i].data)[0] == type; }
static int avi_vic(void) { return slot(_HSW_VIDEO_DIP_AVI_DATA_A)[4 + 4]; }

/* the slot that is wanted, written out: 3 where nothing else needs it, else 1 */
static int wanted(int asked, int d, int mode, int what, bool after_3d)
{
	if (asked != 3)
		return asked >= 0 && asked < 5 ? asked : 0;
	if (d == SINK_PLUS)
		return 1; /* HDR10+ may start at any moment */
	if (what == HDR_TUNNEL)
		return 3; /* no vendor packet with it */
	if (d == SINK_NO_VSI)
		return mode == M_3D || after_3d ? 1 : 3;
	if (mode == M_3D || after_3d)
		return 1; /* it says that there is 3D, or that it ended */
	if (mode == M_24 && (d == SINK_NO_VIC || d == SINK_OLD))
		return 1; /* it says which mode it is, and nothing else can */
	return 3;
}

static void chosen(void)
{
	int d, asked, mode, what, i;
	size_t v;

	for (v = 1; v < ARRAY_SIZE(VERSIONS); v++)
		for (d = 0; d < SINKS_N; d++)
			for (asked = -1; asked <= 5; asked++)
				for (mode = 0; mode < MODES_N; mode++)
					for (what = 0; what < WHAT_N; what++) {
						struct intel_crtc_state s, next, third, off;
						const int want = wanted(asked, d, mode, what, false);
						int w;

						if (what == PLUS && d != SINK_PLUS)
							continue;
						sink(d);
						start(VERSIONS[v]);
						hdmi_hdr_slot = asked;
						if (!compute(&s, NULL, mode, what, 5)) {
							/* (what the driver refuses, it refuses with any choice) */
							struct intel_crtc_state t;

							hdmi_hdr_slot = 0;
							CHECK(!compute(&t, NULL, mode, what, 5), "refused with %d alone: display %d, mode %d, %d", asked, d, mode, what);
							continue;
						}
						modeset(&s);
						readback(&s, "chosen");
						told(&s, what != SDR && what != DV, "chosen");
						if (what == SDR || what == DV) {
							struct intel_crtc_state t;

							CHECK(where(5) == -1, "HDR metadata without HDR");
							hdmi_hdr_slot = 0;
							compute(&t, NULL, mode, what, 5);
							CHECK(!memcmp(&t.infoframes, &s.infoframes, sizeof(t.infoframes)),
							      "without HDR, %d is not as 0: display %d, mode %d, %d", asked, d, mode, what);
							continue;
						}
						w = where(5);
						CHECK(w == want, "asked %d, display %d, mode %d, %d, version %d: in %d, not %d", asked, d, mode, what, dev.ver, w, want);
						for (i = 0; i < 4; i++)
							if (!in(w, i) && i != 2 && i != 3)
								CHECK(!(CTL & SLOTS[i].bit), "the %s slot is on as well", SLOTS[i].name);
						CHECK(is(2, 0x83) == !in(w, 2), "the name of the source: %d", w);
						/* the mode is said once and only once: by its CTA VIC or by its HDMI VIC */
						if (mode == M_24 && what != HDR_TUNNEL && d != SINK_NO_VSI) {
							const bool vendor = is(3, 0x81) && what != PLUS && slot(SLOTS[3].data)[4 + 4] == 0x20 &&
									    slot(SLOTS[3].data)[4 + 5] == 3;

							CHECK(avi_vic() == (vendor ? 0 : 93), "2160p24: VIC %d, %s HDMI VIC", avi_vic(), vendor ? "an" : "no");
							CHECK((w == 3) <= !vendor, "2160p24: both in the vendor slot");
						}
						if (what == PLUS)
							CHECK(is(3, 0x81) && w != 3, "HDR10+ is gone");

						/* new metadata within the mode, whatever the parameter says by then: the same
						 * slot, and nothing else of the output touched */
						for (i = 0; i < 5; i++) {
							hdmi_hdr_slot = i;
							CHECK(compute(&next, &s, mode, what, 6) && next.hdmi_drm_dip == s.hdmi_drm_dip &&
							      same_but_hdr(&s, &next), "asked %d then %d: another slot within the mode", asked, i);
						}
						off_seen = 0;
						fewest = 3;
						intel_ddi_update_pipe_hdmi(&enc, &next, NULL);
						CHECK(w != 4 || fewest == 2, "new metadata: %d of the three at a time", fewest);
						CHECK(where(6) == w && !(off_seen & ~(bits(w) | (what == PLUS ? VIDEO_DIP_ENABLE_VS_HSW : 0))),
						      "new metadata: in %d, not %d, turned off %x", where(6), w, off_seen);
						readback(&next, "new metadata");
						/* the same ones again: nothing is written (HDR10+ apart) */
						writes = 0;
						intel_hdmi_fastset_infoframes(&enc, &next, NULL);
						CHECK(!writes, "the same metadata written again (%d)", writes);
						/* and put back where the sound's start lost them, in any of theirs */
						for (i = 0; i < 4; i++)
							if (in(w, i)) {
								CTL &= ~SLOTS[i].bit;
								CHECK(intel_hdmi_sync_drm_infoframe(&enc, &next) && where(6) == w, "not put back in the %s slot", SLOTS[i].name);
							}

						/* the next mode, or the output off and on: the choice of now */
						hdmi_hdr_slot = 1;
						compute(&third, &next, mode == M_60 ? M_1080 : M_60, what == PLUS ? HDR : what, 7);
						CHECK(intel_hdmi_drm_dip_type(third.hdmi_drm_dip) == HDMI_PACKET_TYPE_GAMUT_METADATA, "the next mode keeps the slot");
						off = next;
						off.hw.active = false;
						compute(&third, &off, mode, what, 7);
						CHECK(intel_hdmi_drm_dip_type(third.hdmi_drm_dip) == HDMI_PACKET_TYPE_GAMUT_METADATA, "off and on keeps the slot");
						/* HDR that starts within the mode of a picture in SDR: the choice of now as well */
						if (what == HDR) {
							compute(&off, NULL, mode, SDR, 0);
							compute(&third, &off, mode, HDR, 7);
							CHECK(intel_hdmi_drm_dip_type(third.hdmi_drm_dip) == HDMI_PACKET_TYPE_GAMUT_METADATA, "the start of HDR keeps the slot of SDR");
							/* ... and it ends as it would with any other */
							start(VERSIONS[v]);
							modeset(&s);
							compute(&third, &s, mode, SDR, 0);
							CHECK(!same_but_hdr(&s, &third), "the end of HDR would leave the output as it is");
							modeset(&third);
							CHECK(where(5) == -1 && is(2, 0x83), "the end of HDR");
							readback(&third, "the end of HDR");
						}
					}

	/* after 3D its vendor InfoFrame has to say that it ended */
	for (d = 0; d < SINKS_N; d++) {
		struct intel_crtc_state s, next;

		sink(d);
		start(13);
		hdmi_hdr_slot = 3;
		compute(&s, NULL, M_3D, SDR, 0);
		compute(&next, &s, M_1080, HDR, 5);
		modeset(&next);
		CHECK(where(5) == wanted(3, d, M_1080, HDR, true), "after 3D, display %d: in %d", d, where(5));
	}

	/* Dolby Vision has its own packet there: never free with it, even if HDR metadata were asked for with it */
	for (i = 0; i < 2; i++) {
		static const u8 byte = 5;
		struct drm_property_blob hdr = { &byte, 1 };
		struct intel_digital_connector_state cs = { { &con.base, &hdr, NULL }, true };
		struct intel_crtc_state s = { .output = INTEL_OUTPUT_HDMI, .has_infoframe = true, .dv_lab_hdr10t = i };

		sink(SINK_PLAIN);
		start(13);
		s.hw.adjusted_mode = MODES[M_60];
		hdmi_hdr_slot = 3;
		intel_hdmi_choose_drm_dip(&s, &cs.base);
		CHECK(s.hdmi_drm_dip == (i ? INTEL_HDMI_DRM_DIP_VENDOR : INTEL_HDMI_DRM_DIP_GMP), "with the tunnel, HDR in it %d: %d", i, s.hdmi_drm_dip);
	}

	/* display version 9 has its own choice */
	for (asked = 0; asked < 5; asked++) {
		struct intel_crtc_state s;

		for (i = 0; i < 2; i++) {
			sink(SINK_PLAIN);
			start(9);
			dev.params.hdmi_hdr_gmp = i;
			hdmi_hdr_slot = asked;
			compute(&s, NULL, M_60, HDR, 5);
			modeset(&s);
			CHECK(where(5) == (i ? 1 : -1), "version 9, %d, asked %d: in %d", i, asked, where(5));
			readback(&s, "version 9");
			told(&s, i, "version 9");
		}
	}
	/* each slot its name */
	for (i = 0; i < 5; i++)
		for (asked = 0; asked < i; asked++)
			CHECK(strcmp(intel_hdmi_drm_dip_name(INTEL_HDMI_DRM_DIP_DRM + i), intel_hdmi_drm_dip_name(INTEL_HDMI_DRM_DIP_DRM + asked)), "two slots of a name");
}
#endif

int main(void)
{
	as_it_comes();
#if WITH_SLOT
	chosen();
#endif
	printf("checks %d failed %d\n", checks, failed);
	return 0;
}
