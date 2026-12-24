// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// HDR10+ over DisplayPort on i915 (dp_hdr10plus.py): the functions of the driver, cut out of its source, over registers
// that are an array. What stands in for the rest of the driver is here: nothing of the slots, their bits or their
// bytes, which come from the kernel's own headers and functions.
//
// Lines that start with "= " are the reads and writes of every configuration without HDR10+: dp_hdr10plus.py compares
// them with those of the source without the patch.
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
#define min_t(t, a, b) ((t)(a) < (t)(b) ? (t)(a) : (t)(b))
#define fallthrough __attribute__((__fallthrough__))
static int warned, checks, failed;
#define drm_WARN_ON(d, c) ({ bool w_ = (c); (void)(d); if (w_) warned++; w_; })
#define WARN_ON(c) drm_WARN_ON(0, c)
#define MISSING_CASE(x) (warned++)
#define drm_dbg_kms(d, ...) ((void)(d))
#define drm_info_once(d, ...) ((void)(d))

#include <linux/hdmi.h>
#include "intel_hdr10plus.h"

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
struct dp_sdp_header { u8 HB0, HB1, HB2, HB3; } __packed;
struct dp_sdp { struct dp_sdp_header sdp_header; u8 db[32]; } __packed;
struct drm_dp_vsc_sdp { u8 b[8]; };
struct drm_dp_as_sdp { u8 b[8]; };
enum { INTEL_OUTPUT_HDMI, INTEL_OUTPUT_DP, INTEL_OUTPUT_DP_MST };
enum transcoder { TRANSCODER_A };

struct intel_display { int ver; void *drm; } dev;
struct intel_crtc_state;
struct drm_connector_state;
struct intel_encoder { int type; void *devdata; } enc;
struct intel_digital_port {
	struct intel_encoder base;
	void (*write_infoframe)(struct intel_encoder *, const struct intel_crtc_state *, unsigned int, const void *, ssize_t);
	void (*read_infoframe)(struct intel_encoder *, const struct intel_crtc_state *, unsigned int, void *, ssize_t);
	u32 (*infoframes_enabled)(struct intel_encoder *, const struct intel_crtc_state *);
} port;
struct drm_crtc { int dummy; } crtc;
struct intel_crtc_state {
	struct { struct drm_crtc *crtc; } uapi;
	enum transcoder cpu_transcoder;
	bool has_psr, has_panel_replay;
	int output;
	struct {
		u32 enable, gcp;
		union hdmi_infoframe avi, spd, hdmi, drm;
		u8 hdr10plus[DRM_HDR10PLUS_INFOFRAME_SIZE];
		struct drm_dp_vsc_sdp vsc;
		struct drm_dp_as_sdp as_sdp;
	} infoframes;
};
struct drm_property_blob { const void *data; size_t length; };
struct drm_connector_state { struct drm_property_blob *hdr_output_metadata, *hdr10plus_vsif; };
struct intel_digital_connector_state { struct drm_connector_state base; bool dv_lab_standard; };
struct intel_connector { bool hdr10plus_sink; u8 hdr10plus_sink_version; } con;
struct intel_dp { struct intel_connector *attached_connector; } dp = { &con };
struct intel_atomic_state { const struct intel_crtc_state *old; };

#define to_intel_display(x) ((void)(x), &dev)
#define enc_to_dig_port(e) ((void)(e), &port)
#define enc_to_intel_dp(e) ((void)(e), &dp)
#define to_intel_digital_connector_state(s) ((const struct intel_digital_connector_state *)(s))
#define to_intel_crtc(c) (c)
#define intel_atomic_get_old_crtc_state(s, c) ((void)(c), (s)->old)
#define DISPLAY_VER(d) ((d)->ver)
#define IS_DISPLAY_VER(d, a, b) ((d)->ver >= (a) && (d)->ver <= (b))
#define HAS_DDI(d) ((void)(d), true)
#define HAS_AS_SDP(d) ((d)->ver >= 13)
#define HAS_DSC(d) ((d)->ver >= 11)
#define intel_crtc_has_type(s, t) ((s)->output == (t))
#define intel_bios_encoder_is_lspcon(x) ((void)(x), false)
#define intel_dp_pcon_dv_candidate(p) ((void)(p), true)
#define intel_hdmi_drm_in_gmp(s) ((void)(s), false)
#define g4x_infoframe_enable(t) ((void)(t), 0u)

static u32 regs[0x1000];
static bool tracing;
static u32 off_seen; /* the enable bits that a write turned off since the last start */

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
	if (r.reg == _HSW_VIDEO_DIP_CTL_A)
		off_seen |= regs[(r.reg - 0x60000) / 4] & ~v;
	regs[(r.reg - 0x60000) / 4] = v;
	if (tracing)
		printf("= w %05x %08x\n", r.reg, v);
}
#define intel_de_posting_read(d, r) ((void)intel_de_read(d, r))

static ssize_t drm_dp_vsc_sdp_pack(const struct drm_dp_vsc_sdp *vsc, struct dp_sdp *sdp)
{
	sdp->sdp_header = (struct dp_sdp_header){ 0, DP_SDP_VSC, 5, 0x13 };
	memcpy(&sdp->db[16], vsc->b, sizeof(vsc->b));
	return sizeof(*sdp);
}

static int intel_dp_vsc_sdp_unpack(struct drm_dp_vsc_sdp *vsc, const void *buffer, size_t size)
{
	const struct dp_sdp *sdp = buffer;

	memset(vsc, 0, sizeof(*vsc));
	if (size < sizeof(*sdp) || sdp->sdp_header.HB0 || sdp->sdp_header.HB1 != DP_SDP_VSC ||
	    sdp->sdp_header.HB2 != 5 || sdp->sdp_header.HB3 != 0x13)
		return -EINVAL;
	memcpy(vsc->b, &sdp->db[16], sizeof(vsc->b));
	return 0;
}

static ssize_t intel_dp_as_sdp_pack(const struct drm_dp_as_sdp *as, struct dp_sdp *sdp, size_t size)
{
	sdp->sdp_header = (struct dp_sdp_header){ 0, DP_SDP_ADAPTIVE_SYNC, 2, 9 };
	memcpy(sdp->db, as->b, sizeof(as->b));
	return size;
}

/* what DRM makes of HDR_OUTPUT_METADATA: the InfoFrame itself is the test's */
static int drm_hdmi_infoframe_set_hdr_metadata(struct hdmi_drm_infoframe *frame, const struct drm_connector_state *s)
{
	const u8 *b = s->hdr_output_metadata->data;
	int i;

	hdmi_drm_infoframe_init(frame);
	frame->eotf = 2;
	for (i = 0; i < 3; i++) {
		frame->display_primaries[i].x = 1000 + b[0] + i;
		frame->display_primaries[i].y = 2000 + b[0] + i;
	}
	frame->max_display_mastering_luminance = 1000 + b[0];
	frame->max_cll = 700 + b[0];
	frame->max_fall = 300;
	return 0;
}

static void intel_ddi_set_dp_msa(const struct intel_crtc_state *a, const struct drm_connector_state *b) { (void)a; (void)b; }
#define intel_backlight_update(a, b, c, d) ((void)(a))
#define drm_connector_update_privacy_screen(a) ((void)(a))

#include "cut.inc"

#define CHECK(c, ...) do { checks++; if (!(c)) { failed++; printf("FAILED line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static const u8 *slot(u32 base) { return (const u8 *)&regs[(base - 0x60000) / 4]; }
#define CTL regs[(_HSW_VIDEO_DIP_CTL_A - 0x60000) / 4]
#define SLOTS (VIDEO_DIP_ENABLE_VSC_HSW | VIDEO_DIP_ENABLE_AVI_HSW | VIDEO_DIP_ENABLE_VS_HSW | VIDEO_DIP_ENABLE_GMP_HSW | \
	       VIDEO_DIP_ENABLE_SPD_HSW | VIDEO_DIP_ENABLE_AS_ADL | VIDEO_DIP_ENABLE_DRM_GLK)

static void start(int ver)
{
	size_t i;

	dev.ver = ver;
	for (i = 0; i < ARRAY_SIZE(regs); i++)
		regs[i] = 0xa5000000 | i; /* what a slot held before */
	CTL = VDIP_ENABLE_PPS;
	port.write_infoframe = hsw_write_infoframe;
	port.read_infoframe = hsw_pcon_dv_read_infoframe;
	port.infoframes_enabled = hsw_pcon_dv_infoframes_enabled;
	con = (struct intel_connector){ true, 1 };
	off_seen = 0;
}

enum { HDR = 1, VSC = 2, AS = 4, TUNNEL = 8, PLUS = 16 };
static u8 hdr_bytes = 7, plus_bytes[DRM_HDR10PLUS_VSIF_SIZE] = { 0x8b, 0x84, 0x90, 0x40, 1, 2, 3 };
static struct drm_property_blob hdr_blob = { &hdr_bytes, 1 }, plus_blob = { plus_bytes, sizeof(plus_bytes) };

static bool psr;

static int compute(struct intel_crtc_state *s, int what, u8 scene)
{
	struct intel_digital_connector_state cs = {
		{ what & HDR ? &hdr_blob : NULL, what & PLUS ? &plus_blob : NULL }, what & TUNNEL };
	int i, ret = 0;

	memset(s, 0, sizeof(*s));
	s->output = INTEL_OUTPUT_DP;
	s->uapi.crtc = &crtc;
	s->has_psr = psr;
	if (what & VSC) {
		s->infoframes.enable |= intel_hdmi_infoframe_enable(DP_SDP_VSC);
		s->infoframes.vsc.b[0] = 0x66;
	}
	if (what & AS) {
		s->infoframes.enable |= intel_hdmi_infoframe_enable(DP_SDP_ADAPTIVE_SYNC);
		s->infoframes.as_sdp.b[0] = 0x77;
	}
	intel_dp_compute_hdr_metadata_infoframe_sdp(&dp, s, &cs.base);
	if (what & TUNNEL) {
		s->infoframes.avi.avi = (struct hdmi_avi_infoframe){ .type = HDMI_INFOFRAME_TYPE_AVI, .version = 2,
								     .length = HDMI_AVI_INFOFRAME_SIZE, .video_code = 97 };
		hdmi_dolby_vendor_infoframe_init(&s->infoframes.hdmi.vendor.dolby);
		s->infoframes.enable |= intel_hdmi_infoframe_enable(HDMI_INFOFRAME_TYPE_AVI) |
					intel_hdmi_infoframe_enable(HDMI_INFOFRAME_TYPE_VENDOR);
	}
	for (i = 5; i < DRM_HDR10PLUS_VSIF_SIZE; i++)
		plus_bytes[i] = scene + i;
#if WITH_DP
	ret = intel_dp_compute_hdr10plus(&dp, s, &cs.base);
#endif
	return ret;
}

/* a configuration set with its mode, or by a fastset from another one */
static void modeset(const struct intel_crtc_state *s) { intel_dp_set_infoframes(&enc, true, s, NULL); }
static void fastset(const struct intel_crtc_state *old, const struct intel_crtc_state *s)
{
	struct intel_atomic_state state = { old };

	off_seen = 0;
	intel_ddi_update_pipe_dp(&state, &enc, s, NULL);
}

/* the read back is the configuration, as the driver's check of the state compares them */
static void readback(const struct intel_crtc_state *s, const char *name)
{
	struct intel_crtc_state r = { .output = s->output, .cpu_transcoder = s->cpu_transcoder };
	const bool was = tracing;

	/* (the check of a mode with the tunnel reads whose vendor packet it is: three reads more) */
	tracing = was && !(s->infoframes.enable & intel_hdmi_infoframe_enable(HDMI_INFOFRAME_TYPE_VENDOR));
	r.infoframes.enable = intel_hdmi_infoframes_enabled(&enc, &r);
	intel_read_dp_vsc_sdp(&enc, &r, &r.infoframes.vsc);
	intel_read_dp_hdr_metadata_infoframe_sdp(&enc, &r, &r.infoframes.drm.drm);
	CHECK(!memcmp(&r.infoframes.vsc, &s->infoframes.vsc, sizeof(r.infoframes.vsc)),
	      "%s, version %d: the colorimetry read back is another", name, dev.ver);
	CHECK(r.infoframes.enable == s->infoframes.enable, "%s, version %d: slots read back %x, not %x", name, dev.ver,
	      r.infoframes.enable, s->infoframes.enable);
	if (!was || (s->infoframes.enable & intel_hdmi_infoframe_enable(HDMI_PACKET_TYPE_GAMUT_METADATA)))
		CHECK(!memcmp(&r.infoframes.drm.drm, &s->infoframes.drm.drm, sizeof(r.infoframes.drm.drm)),
		      "%s, version %d: the HDR metadata read back are others", name, dev.ver);
	CHECK(!memcmp(r.infoframes.hdr10plus, s->infoframes.hdr10plus, sizeof(r.infoframes.hdr10plus)),
	      "%s, version %d: the HDR10+ metadata read back are others", name, dev.ver);
	tracing = was;
}

/* (the first two send HDR10+ in the VSC slot: with_vsc(); the others in the gamut metadata one: with()) */
#define IN_VSC 2
static const int VERSIONS[] = { 9, 10, 11, 12, 13, 14, 20, 30 };

/* without HDR10+: every configuration, set with its mode, and by a fastset from every other one, and turned off */
static void without(void)
{
	size_t v;
	int a, b;

	for (v = 0; v < ARRAY_SIZE(VERSIONS); v++) {
		for (a = 0; a < 16; a++) {
			for (b = 0; b < 16; b++) {
				struct intel_crtc_state from, to;

				if ((a & (HDR | TUNNEL)) == (HDR | TUNNEL) || (b & (HDR | TUNNEL)) == (HDR | TUNNEL))
					continue; /* (the driver refuses HDR metadata with the tunnel) */
				if (VERSIONS[v] < 13 && ((a | b) & AS))
					continue; /* (no slot for it) */
				start(VERSIONS[v]);
				compute(&from, a, 0);
				compute(&to, b, 0);
				tracing = true;
				printf("= version %d, %d to %d\n", VERSIONS[v], a, b);
				modeset(&from);
				readback(&from, "without HDR10+");
				fastset(&from, &to);
				readback(&to, "without HDR10+, fastset");
				intel_dp_set_infoframes(&enc, false, &to, NULL);
				tracing = false;
			}
		}
	}
	CHECK(warned == 0, "%d warnings", warned);
}

#if WITH_DP
/* the slots of a configuration with HDR10+, against the same one without it */
static void slots(const struct intel_crtc_state *s, int what, u8 scene, const char *name)
{
	static u32 with[ARRAY_SIZE(regs)];
	struct intel_crtc_state plain;
	const u8 *g = slot(_HSW_VIDEO_DIP_GMP_DATA_A), *a = slot(_HSW_VIDEO_DIP_AVI_DATA_A);
	const u32 on = CTL & SLOTS;
	u8 hdr[32], avi[32], want[36] = { 0x00, 0x81, 0x1d, 0x13 << 2, 0x01, 27 };
	int i;

	for (i = 5; i < DRM_HDR10PLUS_VSIF_SIZE; i++)
		plus_bytes[i] = scene + i;
	memcpy(&want[6], plus_bytes, sizeof(plus_bytes));
	CHECK(!memcmp(g, want, sizeof(want)), "%s: the slot of 36 bytes does not hold the HDR10+ packet", name);
	CHECK(g[0] == 0 && g[1] == 0x81, "%s: header %02x %02x", name, g[0], g[1]);
	memcpy(avi, a, sizeof(avi));
	memcpy(with, regs, sizeof(regs));

	/* the packets of today: the same bytes, the HDR one in its other slot, and each one on */
	compute(&plain, what & ~PLUS, scene);
	start(dev.ver);
	modeset(&plain);
	memcpy(hdr, slot(_HSW_VIDEO_DIP_GMP_DATA_A), sizeof(hdr));
	CHECK(!memcmp(avi, hdr, sizeof(hdr)), "%s: the HDR packet is not the one of today, byte for byte", name);
	CHECK(on == ((CTL & SLOTS) | VIDEO_DIP_ENABLE_AVI_HSW), "%s: slots on %x, today %x", name, on, CTL & SLOTS);
	CHECK(!(on & VIDEO_DIP_ENABLE_VS_HSW), "%s: the vendor slot is on", name);
	CHECK(with[(_HSW_VIDEO_DIP_VS_DATA_A - 0x60000) / 4] == regs[(_HSW_VIDEO_DIP_VS_DATA_A - 0x60000) / 4],
	      "%s: the vendor slot was written", name);
	for (i = 0; i < 9; i++) {
		CHECK(!(what & VSC) || with[(_HSW_VIDEO_DIP_VSC_DATA_A - 0x60000) / 4 + i] ==
		      regs[(_HSW_VIDEO_DIP_VSC_DATA_A - 0x60000) / 4 + i], "%s: the colorimetry packet changed", name);
		CHECK(!(what & AS) || with[(_ADL_VIDEO_DIP_AS_DATA_A - 0x60000) / 4 + i] ==
		      regs[(_ADL_VIDEO_DIP_AS_DATA_A - 0x60000) / 4 + i], "%s: the sync packet changed", name);
	}
	memcpy(regs, with, sizeof(regs));
}

static void with(void)
{
	size_t v;
	int extra;

	for (v = IN_VSC; v < ARRAY_SIZE(VERSIONS); v++) {
		for (extra = 0; extra < 8; extra += 2) {
			const int what = HDR | PLUS | (VERSIONS[v] >= 13 ? extra : extra & ~AS);
			struct intel_crtc_state s, next, same, hdr, other, tunnel;

			/* the first frame with the mode, then the next scene, a repeated one, and its end */
			start(VERSIONS[v]);
			CHECK(compute(&s, what, 10) == 0, "refused");
			modeset(&s);
			readback(&s, "HDR10+");
			slots(&s, what, 10, "HDR10+");

			compute(&next, what, 60);
			fastset(&s, &next);
			CHECK((off_seen & SLOTS) == VIDEO_DIP_ENABLE_GMP_HSW,
			      "version %d: the next metadata stop the packets %x, not theirs alone", VERSIONS[v], off_seen);
			readback(&next, "HDR10+, next scene");
			slots(&next, what, 60, "HDR10+, next scene");

			/* a commit that asks for the packets again with nothing changed writes them all, as today */
			compute(&same, what, 60);
			fastset(&next, &same);
			CHECK(off_seen & VIDEO_DIP_ENABLE_AVI_HSW, "nothing changed, and not all written");
			readback(&same, "HDR10+, the same again");

			/* other packets that change with the metadata go out too */
			compute(&other, what ^ VSC, 90);
			fastset(&same, &other);
			readback(&other, "HDR10+ and the colorimetry");
			slots(&other, what ^ VSC, 90, "HDR10+ and the colorimetry");
			CHECK(!!(CTL & VIDEO_DIP_ENABLE_VSC_HSW) == !!((what ^ VSC) & VSC), "the colorimetry packet stayed");
			compute(&next, what ^ VSC, 91);
			next.infoframes.vsc.b[1] = 0x12;
			fastset(&other, &next);
			CHECK(!((what ^ VSC) & VSC) || slot(_HSW_VIDEO_DIP_VSC_DATA_A)[4 + 17] == 0x12,
			      "the colorimetry changed with the metadata, and not its packet");
			hdr_bytes = 9;
			compute(&other, what ^ VSC, 92);
			other.infoframes.vsc.b[1] = 0x12;
			fastset(&next, &other);
			CHECK(off_seen & VIDEO_DIP_ENABLE_AVI_HSW, "other HDR metadata, and not their packet");
			other.infoframes.vsc.b[1] = 0;
			fastset(&next, &other);
			slots(&other, what ^ VSC, 92, "HDR10+ and other HDR metadata");
			readback(&other, "HDR10+ and other HDR metadata");
			/* a packet that starts or ends with the metadata of a frame, whatever is in it */
			compute(&next, what ^ VSC, 93);
			next.infoframes.enable ^= intel_hdmi_infoframe_enable(DP_SDP_VSC);
			fastset(&other, &next);
			CHECK(!!(CTL & VIDEO_DIP_ENABLE_VSC_HSW) == !!(next.infoframes.enable & intel_hdmi_infoframe_enable(DP_SDP_VSC)),
			      "a packet that starts, or ends, with the metadata does not");
			fastset(&next, &other);

			/* to HDR10 and back within the mode: HDR never without its packet afterwards, no slot left on */
			compute(&hdr, (what ^ VSC) & ~PLUS, 0);
			fastset(&other, &hdr);
			readback(&hdr, "HDR10 after HDR10+");
			CHECK(!(CTL & VIDEO_DIP_ENABLE_AVI_HSW), "the AVI slot stays on after HDR10+");
			CHECK(slot(_HSW_VIDEO_DIP_GMP_DATA_A)[1] == 0x87, "HDR10 after HDR10+: no HDR packet");
			compute(&s, what ^ VSC, 20);
			fastset(&hdr, &s);
			slots(&s, what ^ VSC, 20, "HDR10+ within the mode");
			readback(&s, "HDR10+ within the mode");
			hdr_bytes = 7;

			/* to the Dolby Vision tunnel, whose packets take the same two slots */
			intel_dp_set_infoframes(&enc, false, &s, NULL);
			CHECK(!(CTL & SLOTS), "a slot stays on with the output off: %x", CTL & SLOTS);
			compute(&tunnel, TUNNEL, 0);
			modeset(&tunnel);
			CHECK(intel_hdmi_infoframes_enabled(&enc, &tunnel) == tunnel.infoframes.enable, "the tunnel read back");
		}
	}
	CHECK(warned == 0, "%d warnings", warned);

	/* what sends it: a version from 11 on, whose VSC slot is never touched for it */
	start(11);
	{
		struct intel_crtc_state s;

		CHECK(compute(&s, HDR | PLUS, 1) == 0 && intel_hdr10plus_active(s.infoframes.hdr10plus),
		      "version 11: not sent without the colorimetry packet");
		modeset(&s);
		CHECK(!(CTL & (VIDEO_DIP_ENABLE_VSC_HSW | VSC_DIP_SW_HEA_DATA)), "version 11: the VSC slot is in use");
	}

	/* who takes it: versions, no HDR10+ in the display, the tunnel; and no HDR metadata, nothing sent, nothing refused */
	{
		struct intel_crtc_state s;

		start(12);
		con = (struct intel_connector){ false, 1 };
		CHECK(compute(&s, HDR | PLUS, 1) == -EINVAL, "sent to a display that declares no HDR10+");
		con = (struct intel_connector){ true, 0 };
		CHECK(compute(&s, HDR | PLUS, 1) == -EINVAL, "version 1 sent to a display of version 0");
		plus_bytes[3] = 0;
		CHECK(compute(&s, HDR | PLUS, 1) == 0 && intel_hdr10plus_active(s.infoframes.hdr10plus), "version 0 refused");
		plus_bytes[3] = 0x40;
		con = (struct intel_connector){ true, 1 };
		CHECK(compute(&s, TUNNEL | PLUS, 1) == -EINVAL, "sent with the tunnel");
		CHECK(compute(&s, PLUS | VSC, 1) == 0 && !intel_hdr10plus_active(s.infoframes.hdr10plus),
		      "sent, or refused, without HDR metadata");
		modeset(&s);
		CHECK((CTL & SLOTS) == VIDEO_DIP_ENABLE_VSC_HSW, "without HDR metadata: slots on %x", CTL & SLOTS);
		readback(&s, "without HDR metadata");
	}
}

/* the slots of a configuration with HDR10+ before version 11, against the same one without it */
static void slots_vsc(const struct intel_crtc_state *s, u8 scene, const char *name)
{
	static u32 with[ARRAY_SIZE(regs)];
	struct intel_crtc_state plain = *s;
	const u32 on = CTL & SLOTS, source = CTL & VSC_SELECT_MASK;
	u8 vsc[36], avi[32], want[36] = { 0x00, 0x81, 0x1d, 0x13 << 2, 0x01, 27 };
	int i;

	for (i = 5; i < DRM_HDR10PLUS_VSIF_SIZE; i++)
		plus_bytes[i] = scene + i;
	memcpy(&want[6], plus_bytes, sizeof(plus_bytes));
	CHECK(!memcmp(slot(_HSW_VIDEO_DIP_VSC_DATA_A), want, sizeof(want)),
	      "%s: the VSC slot does not hold the HDR10+ packet", name);
	CHECK(source == VSC_DIP_SW_HEA_DATA, "%s: the data of the VSC slot are the hardware's (%x)", name, source);
	memcpy(avi, slot(_HSW_VIDEO_DIP_AVI_DATA_A), sizeof(avi));
	memcpy(with, regs, sizeof(regs));

	/* the packets of today: the same bytes, the colorimetry one in its other slot, and each one on */
	memset(plain.infoframes.hdr10plus, 0, sizeof(plain.infoframes.hdr10plus));
	start(dev.ver);
	modeset(&plain);
	memcpy(vsc, slot(_HSW_VIDEO_DIP_VSC_DATA_A), sizeof(vsc));
	CHECK(!memcmp(avi, vsc, sizeof(avi)), "%s: the colorimetry packet is not the one of today", name);
	for (i = sizeof(avi); i < (int)sizeof(vsc); i++)
		CHECK(!vsc[i], "%s: the colorimetry packet of today goes on past the AVI slot", name);
	CHECK(on == ((CTL & SLOTS) | VIDEO_DIP_ENABLE_AVI_HSW), "%s: slots on %x, today %x", name, on, CTL & SLOTS);
	CHECK(!(on & VIDEO_DIP_ENABLE_VS_HSW), "%s: the vendor slot is on", name);
	CHECK(with[(_HSW_VIDEO_DIP_VS_DATA_A - 0x60000) / 4] == regs[(_HSW_VIDEO_DIP_VS_DATA_A - 0x60000) / 4],
	      "%s: the vendor slot was written", name);
	for (i = 0; i < 9; i++)
		CHECK(with[(_HSW_VIDEO_DIP_GMP_DATA_A - 0x60000) / 4 + i] == regs[(_HSW_VIDEO_DIP_GMP_DATA_A - 0x60000) / 4 + i],
		      "%s: the HDR packet changed", name);
	memcpy(regs, with, sizeof(regs));
}

static void with_vsc(void)
{
	size_t v;

	for (v = 0; v < IN_VSC; v++) {
		struct intel_crtc_state s, next, same, other, hdr, tunnel, fresh;
		const int what = HDR | VSC | PLUS;
		u32 today;

		/* the first frame with the mode, then the next scene, a repeated one, and other packets with it */
		start(VERSIONS[v]);
		CHECK(compute(&s, what, 10) == 0 && intel_hdr10plus_active(s.infoframes.hdr10plus), "version %d: not sent",
		      VERSIONS[v]);
		modeset(&s);
		readback(&s, "HDR10+ in the VSC slot");
		slots_vsc(&s, 10, "HDR10+ in the VSC slot");
		compute(&next, what, 60);
		fastset(&s, &next);
		CHECK((off_seen & SLOTS) == VIDEO_DIP_ENABLE_VSC_HSW,
		      "version %d: the next metadata stop the packets %x, not theirs alone", VERSIONS[v], off_seen);
		readback(&next, "HDR10+ in the VSC slot, next scene");
		slots_vsc(&next, 60, "HDR10+ in the VSC slot, next scene");
		compute(&same, what, 60);
		fastset(&next, &same);
		CHECK((off_seen & SLOTS) == (VIDEO_DIP_ENABLE_VSC_HSW | VIDEO_DIP_ENABLE_AVI_HSW | VIDEO_DIP_ENABLE_GMP_HSW),
		      "nothing changed, and not all written: %x", off_seen);
		readback(&same, "HDR10+ in the VSC slot, the same again");
		slots_vsc(&same, 60, "HDR10+ in the VSC slot, the same again");
		compute(&other, what, 90);
		other.infoframes.vsc.b[1] = 0x12;
		fastset(&same, &other);
		slots_vsc(&other, 90, "HDR10+ and another colorimetry");
		readback(&other, "HDR10+ and another colorimetry");
		hdr_bytes = 9;
		compute(&next, what, 91);
		fastset(&other, &next);
		slots_vsc(&next, 91, "HDR10+ and other HDR metadata");
		readback(&next, "HDR10+ and other HDR metadata");
		hdr_bytes = 7;

		/* to HDR10 within the mode: every slot, every bit and every byte as a mode set without HDR10+ leaves them */
		compute(&hdr, HDR | VSC, 0);
		start(VERSIONS[v]);
		modeset(&hdr);
		today = CTL;
		modeset(&s);
		fastset(&s, &hdr);
		readback(&hdr, "HDR10 after HDR10+ in the VSC slot");
		CHECK(CTL == today, "version %d: HDR10 after HDR10+ leaves the control register at %x, not %x", VERSIONS[v], CTL, today);
		CHECK(slot(_HSW_VIDEO_DIP_VSC_DATA_A)[1] == DP_SDP_VSC, "HDR10 after HDR10+: no colorimetry packet");
		compute(&s, what, 20);
		fastset(&hdr, &s);
		slots_vsc(&s, 20, "HDR10+ in the VSC slot within the mode");

		/* to the tunnel, and with the output off */
		intel_dp_set_infoframes(&enc, false, &s, NULL);
		CHECK(!(CTL & SLOTS), "a slot stays on with the output off: %x", CTL & SLOTS);
		compute(&tunnel, TUNNEL | VSC, 0);
		modeset(&tunnel);
		readback(&tunnel, "the tunnel after HDR10+ in the VSC slot");
		CHECK((CTL & VSC_SELECT_MASK) == VSC_DIP_HW_DATA_SW_HEA, "the tunnel, with the data of the VSC slot as HDR10+ had them");

		/* with no colorimetry packet, or one that the hardware fills (PSR): refused, and HDR10 goes out as it is */
		start(VERSIONS[v]);
		CHECK(compute(&s, HDR | PLUS, 1) == -EINVAL, "version %d: sent without the colorimetry packet", VERSIONS[v]);
		CHECK(compute(&s, HDR, 1) == 0, "version %d: HDR10 refused without the colorimetry packet", VERSIONS[v]);
		modeset(&s);
		CHECK((CTL & SLOTS) == VIDEO_DIP_ENABLE_GMP_HSW, "without the colorimetry packet: slots on %x", CTL & SLOTS);
		psr = true;
		CHECK(compute(&fresh, what, 1) == -EINVAL, "version %d: sent with PSR", VERSIONS[v]);
		psr = false;

		/* and refused as on the later versions */
		con = (struct intel_connector){ false, 1 };
		CHECK(compute(&s, what, 1) == -EINVAL, "sent to a display that declares no HDR10+");
		con = (struct intel_connector){ true, 1 };
		CHECK(compute(&s, TUNNEL | VSC | PLUS, 1) == -EINVAL, "sent with the tunnel");
	}
	CHECK(warned == 0, "%d warnings", warned);
}
#endif

int main(void)
{
	without();
#if WITH_DP
	with();
	with_vsc();
#endif
	printf("checks %d failed %d\n", checks, failed);
	return failed ? 1 : 0;
}
