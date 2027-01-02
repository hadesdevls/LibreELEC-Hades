// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// hades_output (output_line.py): the function of i915 and the one of amdgpu that make the line, as the patches of the
// recipe leave them, run on outputs put together here, whose packets are written byte by byte from CTA-861 and HDMI, so
// that what each one says is known without the code that is tested.
#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>

typedef uint8_t u8;
typedef uint16_t u16;
typedef uint32_t u32;

static int scnprintf(char *buf, size_t size, const char *format, ...)
{
	va_list args;
	int n;

	va_start(args, format);
	n = vsnprintf(buf, size, format, args);
	va_end(args);
	return size && (size_t)n >= size ? (int)size - 1 : n;
}

#include "drm_dvbridge_output.h"

static unsigned int checks, failed;

static void ok(bool good, const char *what, const char *got, const char *want)
{
	checks++;
	if (good)
		return;
	failed++;
	printf("FAILED %s: %s, not %s\n", what, got, want);
}

// ---- what both functions use of the kernel
struct seq_file {
	void *private;
	char text[256];
};

struct lock {
	int held;
};

struct pipe_ctx;
static int locked, unlocked;

static int drm_modeset_lock_single_interruptible(struct lock *lock)
{
	locked++;
	lock->held++;
	return 0;
}

static void drm_modeset_unlock(struct lock *lock)
{
	unlocked++;
	lock->held--;
}

static void mutex_lock(struct lock *lock)
{
	locked++;
	lock->held++;
}

static void mutex_unlock(struct lock *lock)
{
	unlocked++;
	lock->held--;
}

static void seq_puts(struct seq_file *m, const char *text)
{
	strncat(m->text, text, sizeof(m->text) - 1 - strlen(m->text));
}

#define min_t(type, a, b) ((type)(a) < (type)(b) ? (type)(a) : (type)(b))
#define HDMI_INFOFRAME_HEADER_SIZE 4
#define HDMI_INFOFRAME_TYPE_VENDOR 0x81
#define HDMI_INFOFRAME_TYPE_AVI 0x82
#define HDMI_INFOFRAME_TYPE_SPD 0x83
#define HDMI_INFOFRAME_TYPE_DRM 0x87
#define HDMI_PACKET_TYPE_GAMUT_METADATA 0x0a
#define DP_SDP_VSC 0x07

// ---- i915
#define VIDEO_DIP_DATA_SIZE 32
#define DRM_HDR10PLUS_INFOFRAME_SIZE 31

enum intel_output_format { INTEL_OUTPUT_FORMAT_RGB, INTEL_OUTPUT_FORMAT_YCBCR420, INTEL_OUTPUT_FORMAT_YCBCR444 };

// (here an InfoFrame is its bytes: packing it copies them)
union hdmi_infoframe {
	struct {
		u8 bytes[32];
		int size;
	} raw;
	struct {
		u8 type;	// (the first byte)
	} any;
	struct {
		struct {
			int eotf;
		} drm;
	} drm;
};

// (as intel_hdmi_gmp_hdr.h has it)
enum intel_hdmi_drm_dip {
	INTEL_HDMI_DRM_DIP_NONE, INTEL_HDMI_DRM_DIP_DRM, INTEL_HDMI_DRM_DIP_GMP, INTEL_HDMI_DRM_DIP_SPD,
	INTEL_HDMI_DRM_DIP_VENDOR, INTEL_HDMI_DRM_DIP_REPEATED
};

struct intel_crtc_state {
	struct {
		bool active;
	} hw;
	enum intel_output_format output_format;
	int pipe_bpp;
	bool limited_color_range;
	enum intel_hdmi_drm_dip hdmi_drm_dip;
	struct {
		u32 enable;
		union hdmi_infoframe avi, hdmi;
		struct {
			struct {
				int eotf;
			} drm;
		} drm;
		u8 hdr10plus[DRM_HDR10PLUS_INFOFRAME_SIZE];
		struct {
			int revision, colorimetry;
		} vsc;
	} infoframes;
};

struct intel_crtc {
	struct {
		struct lock mutex;
		struct intel_crtc_state *state;
	} base;
};

#define to_intel_crtc_state(state) (state)

static u32 intel_hdmi_infoframe_enable(unsigned int type)
{
	return type == HDMI_INFOFRAME_TYPE_AVI		 ? 1 :
	       type == HDMI_INFOFRAME_TYPE_VENDOR	 ? 2 :
	       type == HDMI_INFOFRAME_TYPE_DRM		 ? 4 :
	       type == HDMI_PACKET_TYPE_GAMUT_METADATA ? 8 :
	       type == DP_SDP_VSC			 ? 16 :
	       type == HDMI_INFOFRAME_TYPE_SPD		 ? 32 :
							 0;
}

static bool intel_hdr10plus_active(const u8 *frame)
{
	return frame[0] == 0x81;
}

static ssize_t hdmi_infoframe_pack_only(const union hdmi_infoframe *frame, void *buf, size_t size)
{
	if (frame->raw.size < 0 || (size_t)frame->raw.size > size)
		return -EINVAL;
	memcpy(buf, frame->raw.bytes, frame->raw.size);
	return frame->raw.size;
}

#define hades_output_show i915_show
#include "i915.inc"
#undef hades_output_show

// ---- amdgpu
#define MAX_PIPES 6
enum { PIXEL_ENCODING_UNDEFINED, PIXEL_ENCODING_RGB, PIXEL_ENCODING_YCBCR422, PIXEL_ENCODING_YCBCR444, PIXEL_ENCODING_YCBCR420 };
enum { COLOR_DEPTH_UNDEFINED, COLOR_DEPTH_666, COLOR_DEPTH_888, COLOR_DEPTH_101010, COLOR_DEPTH_121212, COLOR_DEPTH_141414, COLOR_DEPTH_161616 };
enum {
	COLOR_SPACE_UNKNOWN, COLOR_SPACE_SRGB, COLOR_SPACE_SRGB_LIMITED, COLOR_SPACE_YCBCR601, COLOR_SPACE_YCBCR709,
	COLOR_SPACE_YCBCR601_LIMITED, COLOR_SPACE_YCBCR709_LIMITED, COLOR_SPACE_2020_RGB_FULLRANGE,
	COLOR_SPACE_2020_RGB_LIMITEDRANGE, COLOR_SPACE_2020_YCBCR_LIMITED, COLOR_SPACE_2020_YCBCR_FULL,
	COLOR_SPACE_YCBCR709_BLACK
};

struct dc_info_packet {
	bool valid;
	uint8_t hb0, hb1, hb2, hb3, sb[32];
};

struct encoder_info_frame {
	struct dc_info_packet avi, vendor, hdr10plus, vsc, hdrsmd;
};

struct dc_stream_state {
	struct {
		int pixel_encoding, display_color_depth;
	} timing;
	int output_color_space;
};

struct pipe_ctx {
	struct dc_stream_state *stream;
	struct pipe_ctx *top_pipe, *prev_odm_pipe;
	struct {
		struct encoder_info_frame encoder_info_frame;
	} stream_res;
};

struct dc_state {
	struct {
		struct pipe_ctx pipe_ctx[MAX_PIPES];
	} res_ctx;
};

struct amdgpu_display_manager {
	struct dc {
		struct dc_state *current_state;
	} *dc;
	struct lock dc_lock;
};

struct amdgpu_device {
	struct amdgpu_display_manager dm;
	struct {
		struct lock mutex;
	} mode_config;
};

struct dm_crtc_state {
	struct dc_stream_state *stream;
};

struct drm_crtc {
	struct amdgpu_device *dev;
	struct lock mutex;
	struct dm_crtc_state *state;
};

#define drm_to_adev(dev) (dev)
#define to_dm_crtc_state(state) (state)
#define hades_output_show amd_show
#include "amd.inc"
#undef hades_output_show

// ---- the outputs
// The payloads of the packets, from PB1. AVI: PB1 Y in 7-5; PB2 C in 7-6; PB3 EC in 6-4 and Q in 3-2; PB5 YQ in 7-6
#define AVI(y, c, ec, q, yq) {(y) << 5, (c) << 6 | 0x28, (ec) << 4 | (q) << 2, 97, (yq) << 6, 0, 0, 0, 0, 0, 0, 0, 0}
#define DOLBY {0x46, 0xd0, 0x00, 0x02}
#define DOLBY_LL {0x46, 0xd0, 0x00, 0x03}
#define PLUS {0x8b, 0x84, 0x90, 0x01, 0x40}
#define HDMI14(vic) {0x03, 0x0c, 0x00, 0x20, vic}

enum { RGB, Y444, Y422, Y420 };

struct output {
	const char *name;
	int format, bpc;
	bool limited;
	int avi_size;
	u8 avi[13];
	int eotf;	// -1: no HDR static metadata
	int vendor_size;
	u8 vendor[27];
	bool plus;	// HDR10+
	int vsc;	// DisplayPort: the colorimetry of the VSC SDP; -1: none
	const char *line;
};

#define NONE -1
static const struct output outputs[] = {
	{"the menus, RGB in full range", RGB, 8, false, 13, AVI(0, 0, 0, 2, 0), NONE, 0, {0}, false, NONE,
	 "format=rgb bpc=8 colorimetry=default range=full signal=sdr avi=rgb/full\n"},
	{"RGB in limited range to a display that does not select it", RGB, 8, true, 13, AVI(0, 0, 0, 0, 0), NONE, 5, HDMI14(3), false, NONE,
	 "format=rgb bpc=8 colorimetry=default range=limited signal=sdr avi=rgb/default\n"},
	{"SDR in YCbCr 4:4:4", Y444, 8, true, 13, AVI(2, 2, 0, 0, 0), NONE, 0, {0}, false, NONE,
	 "format=ycbcr444 bpc=8 colorimetry=bt709 range=limited signal=sdr avi=ycbcr444/limited\n"},
	{"HDR10 in RGB in limited range", RGB, 10, true, 13, AVI(0, 3, 6, 1, 0), 2, 0, {0}, false, NONE,
	 "format=rgb bpc=10 colorimetry=bt2020 range=limited signal=pq avi=rgb/limited\n"},
	{"SDR told as such in the HDR metadata", RGB, 10, false, 13, AVI(0, 0, 0, 2, 0), 0, 0, {0}, false, NONE,
	 "format=rgb bpc=10 colorimetry=default range=full signal=sdr avi=rgb/full\n"},
	{"HDR10 in RGB", RGB, 10, false, 13, AVI(0, 3, 6, 2, 0), 2, 0, {0}, false, NONE,
	 "format=rgb bpc=10 colorimetry=bt2020 range=full signal=pq avi=rgb/full\n"},
	{"HDR10 in YCbCr 4:2:0", Y420, 10, true, 13, AVI(3, 3, 6, 0, 0), 2, 0, {0}, false, NONE,
	 "format=ycbcr420 bpc=10 colorimetry=bt2020 range=limited signal=pq avi=ycbcr420/limited\n"},
	{"HLG", Y420, 10, true, 13, AVI(3, 3, 6, 0, 0), 3, 0, {0}, false, NONE,
	 "format=ycbcr420 bpc=10 colorimetry=bt2020 range=limited signal=hlg avi=ycbcr420/limited\n"},
	{"HDR10+", RGB, 10, false, 13, AVI(0, 3, 6, 2, 0), 2, 0, {0}, true, NONE,
	 "format=rgb bpc=10 colorimetry=bt2020 range=full signal=hdr10plus avi=rgb/full\n"},
	{"the metadata of HDR10+ left on after HDR", RGB, 8, false, 13, AVI(0, 0, 0, 2, 0), NONE, 0, {0}, true, NONE,
	 "format=rgb bpc=8 colorimetry=default range=full signal=sdr avi=rgb/full\n"},
	{"Dolby Vision, the Standard tunnel", RGB, 8, false, 13, AVI(0, 0, 0, 2, 0), NONE, 27, DOLBY, false, NONE,
	 "format=rgb bpc=8 colorimetry=default range=full signal=dv avi=rgb/full\n"},
	{"Dolby Vision, the Low-Latency tunnel", RGB, 8, false, 13, AVI(1, 3, 6, 0, 0), NONE, 27, DOLBY_LL, false, NONE,
	 "format=rgb bpc=8 colorimetry=bt2020 range=full signal=dv avi=ycbcr422/limited\n"},
	{"Dolby Vision with the signal of HDMI 1.4b", RGB, 8, false, 13, AVI(0, 0, 0, 2, 0), NONE, 24, HDMI14(3), false, NONE,
	 "format=rgb bpc=8 colorimetry=default range=full signal=dv avi=rgb/full\n"},
	{"the InfoFrame of Dolby without its signal bit", RGB, 8, false, 13, AVI(0, 0, 0, 2, 0), NONE, 27, {0x46, 0xd0, 0x00, 0x00}, false, NONE,
	 "format=rgb bpc=8 colorimetry=default range=full signal=sdr avi=rgb/full\n"},
	{"HDR10 over the tunnel", RGB, 8, false, 13, AVI(1, 3, 6, 0, 0), 2, 0, {0}, false, NONE,
	 "format=rgb bpc=8 colorimetry=bt2020 range=full signal=pq avi=ycbcr422/limited\n"},
	{"DVI", RGB, 8, false, 0, {0}, NONE, 0, {0}, false, NONE,
	 "format=rgb bpc=8 colorimetry=default range=full signal=sdr avi=none\n"},
	{"DisplayPort, HDR10 in RGB", RGB, 10, false, 0, {0}, 2, 0, {0}, false, 6,
	 "format=rgb bpc=10 colorimetry=bt2020 range=full signal=pq avi=none\n"},
	{"DisplayPort, HDR10 in YCbCr 4:4:4", Y444, 10, true, 0, {0}, 2, 0, {0}, false, 7,
	 "format=ycbcr444 bpc=10 colorimetry=bt2020 range=limited signal=pq avi=none\n"},
};
// (4:2:2 of the display engine itself: amdgpu alone has it)
static const struct output amd_only[] = {
	{"HDR10 in YCbCr 4:2:2", Y422, 12, true, 13, AVI(1, 3, 6, 0, 0), 2, 0, {0}, false, NONE,
	 "format=ycbcr422 bpc=12 colorimetry=bt2020 range=limited signal=pq avi=ycbcr422/limited\n"},
};
#define COUNT(a) (sizeof(a) / sizeof((a)[0]))

static void frame(union hdmi_infoframe *f, u8 type, const u8 *payload, int size)
{
	memset(f, 0, sizeof(*f));
	f->raw.bytes[0] = type;
	f->raw.bytes[1] = 2;
	f->raw.bytes[2] = size;
	f->raw.bytes[3] = 0xee;	// (the checksum: never read)
	memcpy(f->raw.bytes + 4, payload, size);
	f->raw.size = size + 4;
}

// dip: which of HDMI has the HDR metadata, or the one of the gamut metadata as over DisplayPort
enum { OVER_DISPLAYPORT = -1, OWN = INTEL_HDMI_DRM_DIP_DRM };
static const char *of_i915(const struct output *o, int dip, int vsc_revision, int *ret)
{
	static struct seq_file m;
	struct intel_crtc_state s = {.hw.active = true};
	struct intel_crtc crtc = {.base.state = &s};
	const u8 plus[] = PLUS;

	s.output_format = o->format == RGB ? INTEL_OUTPUT_FORMAT_RGB : o->format == Y420 ? INTEL_OUTPUT_FORMAT_YCBCR420 : INTEL_OUTPUT_FORMAT_YCBCR444;
	s.pipe_bpp = o->bpc * 3;
	s.limited_color_range = o->format == RGB && o->limited;	// (i915: of RGB alone)
	// a packet that is off keeps the bytes it had
	frame(&s.infoframes.avi, 0x82, (const u8[])AVI(2, 1, 0, 0, 1), 13);
	frame(&s.infoframes.hdmi, 0x81, (const u8[27])DOLBY, 27);
	s.infoframes.drm.drm.eotf = 3;
	s.infoframes.vsc.revision = 5;
	s.infoframes.vsc.colorimetry = 3;
	if (o->avi_size) {
		s.infoframes.enable |= 1;
		frame(&s.infoframes.avi, 0x82, o->avi, o->avi_size);
	}
	if (o->vendor_size) {
		s.infoframes.enable |= 2;
		frame(&s.infoframes.hdmi, 0x81, o->vendor, o->vendor_size);
	}
	if (o->plus) {
		s.infoframes.enable |= 2;
		memcpy(s.infoframes.hdr10plus, (const u8[]){0x81, 1, 27, 0xee}, 4);
		memcpy(s.infoframes.hdr10plus + 4, plus, sizeof(plus));
	}
	if (o->eotf >= 0) {
		static const u32 slots[] = {0, 4, 8, 32, 2, 4 | 8 | 32};

		s.hdmi_drm_dip = dip == OVER_DISPLAYPORT ? INTEL_HDMI_DRM_DIP_NONE : dip;
		s.infoframes.enable |= dip == OVER_DISPLAYPORT ? 8 : slots[dip];
		// (there is no vendor InfoFrame where the HDR metadata took its slot: what its place holds is not one)
		if (dip == INTEL_HDMI_DRM_DIP_VENDOR)
			frame(&s.infoframes.hdmi, 0x87, (const u8[27])DOLBY, 27);
		s.infoframes.drm.drm.eotf = o->eotf;
	}
	if (o->vsc >= 0) {
		s.infoframes.enable |= 16;
		s.infoframes.vsc.revision = vsc_revision;
		s.infoframes.vsc.colorimetry = o->vsc;
	}
	memset(&m, 0, sizeof(m));
	m.private = &crtc;
	*ret = i915_show(&m, NULL);
	if (crtc.base.mutex.held)
		*ret = 1000;
	return m.text;
}

static void hdmi(struct dc_info_packet *p, u8 type, const u8 *payload, int size)
{
	*p = (struct dc_info_packet){.valid = true, .hb0 = type, .hb1 = 2, .hb2 = size, .sb = {0xee}};
	memcpy(&p->sb[1], payload, size);
}

// (an InfoFrame SDP: at most 28 bytes of payload after its version and its length, 26 for HDR)
static void sdp(struct dc_info_packet *p, u8 type, const u8 *payload, int size)
{
	*p = (struct dc_info_packet){.valid = true, .hb0 = 0, .hb1 = type, .hb2 = 0x1d, .hb3 = 0x4c, .sb = {1, size}};
	memcpy(&p->sb[2], payload, size);
}

// converter: the tunnel through a converter from DisplayPort to HDMI, its InfoFrames as SDPs in other slots
static const char *of_amd(const struct output *o, bool converter, int vsc_revision, int *ret)
{
	static struct seq_file m;
	struct dc_stream_state stream = {{0}}, other = {{0}};
	struct dm_crtc_state state = {&stream};
	struct dc_state current = {0};
	struct dc dc = {&current};
	struct amdgpu_device adev = {.dm.dc = &dc};
	struct drm_crtc crtc = {.dev = &adev, .state = &state};
	struct pipe_ctx *pipe = current.res_ctx.pipe_ctx;
	struct encoder_info_frame *info = &pipe[2].stream_res.encoder_info_frame;
	const u8 plus[27] = PLUS, eotf[26] = {o->eotf};
	const bool dp = !o->avi_size && (o->vsc >= 0 || converter);

	stream.timing.pixel_encoding = o->format == RGB ? PIXEL_ENCODING_RGB : o->format == Y444 ? PIXEL_ENCODING_YCBCR444 : o->format == Y422 ? PIXEL_ENCODING_YCBCR422 : PIXEL_ENCODING_YCBCR420;
	stream.timing.display_color_depth = o->bpc == 6 ? COLOR_DEPTH_666 : o->bpc == 8 ? COLOR_DEPTH_888 : o->bpc == 10 ? COLOR_DEPTH_101010 : o->bpc == 12 ? COLOR_DEPTH_121212 : COLOR_DEPTH_161616;
	// (what amdgpu_dm_get_output_color_space() gives: a YCbCr output has the names without LIMITED unless it is BT.2020)
	if (o->format != RGB)
		stream.output_color_space = o->eotf >= 2 ? COLOR_SPACE_2020_YCBCR_LIMITED : COLOR_SPACE_YCBCR709;
	else if (o->eotf >= 2)
		stream.output_color_space = o->limited ? COLOR_SPACE_2020_RGB_LIMITEDRANGE : COLOR_SPACE_2020_RGB_FULLRANGE;
	else
		stream.output_color_space = o->limited ? COLOR_SPACE_SRGB_LIMITED : COLOR_SPACE_SRGB;
	// the first pipe is of another display, in Dolby Vision; the next ones draw planes of this one and have no packets of it
	pipe[0].stream = &other;
	hdmi(&pipe[0].stream_res.encoder_info_frame.vendor, 0x81, (const u8[27])DOLBY, 27);
	pipe[1].stream = &stream;
	pipe[1].top_pipe = &pipe[2];
	pipe[2].stream = &stream;
	pipe[3].stream = &stream;
	pipe[3].prev_odm_pipe = &pipe[2];
	// a packet that is off keeps the bytes it had
	hdmi(&info->vendor, 0x81, (const u8[27])DOLBY, 27);
	info->vendor.valid = false;
	if (converter) {
		sdp(&info->hdr10plus, 0x82, o->avi, 13);
		if (o->vendor_size)
			sdp(&info->hdrsmd, 0x81, o->vendor, 26);
	} else {
		if (o->avi_size)
			hdmi(&info->avi, 0x82, o->avi, o->avi_size);
		if (o->vendor_size)
			hdmi(&info->vendor, 0x81, o->vendor, o->vendor_size);
		if (o->plus)
			(dp ? sdp : hdmi)(&info->hdr10plus, 0x81, plus, dp ? 26 : 27);
		if (o->eotf >= 0)
			(dp ? sdp : hdmi)(&info->hdrsmd, 0x87, eotf, 26);
		if (o->vsc >= 0) {
			info->vsc = (struct dc_info_packet){.valid = true, .hb1 = 7, .hb2 = vsc_revision, .hb3 = 0x13};
			info->vsc.sb[16] = (o->format == RGB ? 0 : 0x10) | o->vsc;
		}
	}
	memset(&m, 0, sizeof(m));
	m.private = &crtc;
	*ret = amd_show(&m, NULL);
	if (crtc.mutex.held || adev.dm.dc_lock.held)
		*ret = 1000;
	return m.text;
}

static void same(const char *driver, const char *name, const char *got, int ret, const char *want)
{
	char what[160];
	snprintf(what, sizeof(what), "%s: %s (%d)", driver, name, ret);
	ok(ret == 0 && !strcmp(got, want), what, got, want);
}

int main(void)
{
	static const char *const cols[] = {"default", "bt601", "bt709"};
	static const char *const ext[] = {"xvycc601", "xvycc709", "sycc601", "opycc601", "oprgb", "bt2020c", "bt2020", "additional"};
	static const char *const ace[] = {"p3-d65", "p3-dci", "additional"};
	unsigned int i;
	int ret;

	for (i = 0; i < COUNT(outputs); i++) {
		same("i915", outputs[i].name, of_i915(&outputs[i], OWN, 5, &ret), ret, outputs[i].line);
		same("amdgpu", outputs[i].name, of_amd(&outputs[i], false, 5, &ret), ret, outputs[i].line);
		if (outputs[i].eotf < 0)
			continue;
		same("i915, in the DIP of the gamut metadata", outputs[i].name, of_i915(&outputs[i], OVER_DISPLAYPORT, 7, &ret), ret, outputs[i].line);
		// the slots of i915.hdmi_hdr_slot
		for (int dip = INTEL_HDMI_DRM_DIP_GMP; dip <= INTEL_HDMI_DRM_DIP_REPEATED; dip++)
			if (dip != INTEL_HDMI_DRM_DIP_VENDOR || (!outputs[i].vendor_size && !outputs[i].plus))
				same("i915, in another slot of HDMI", outputs[i].name, of_i915(&outputs[i], dip, 5, &ret), ret, outputs[i].line);
	}
	for (i = 0; i < COUNT(amd_only); i++)
		same("amdgpu", amd_only[i].name, of_amd(&amd_only[i], false, 5, &ret), ret, amd_only[i].line);
	// the Standard tunnel (the eleventh) through a converter
	same("amdgpu, through a converter", outputs[10].name, of_amd(&outputs[10], true, 5, &ret), ret, outputs[10].line);
	// a VSC SDP that is for PSR alone says nothing of the colour
	{
		struct output psr = outputs[16];
		const char *want = "format=rgb bpc=10 colorimetry=default range=full signal=pq avi=none\n";

		same("i915", "a VSC SDP for PSR", of_i915(&psr, OWN, 2, &ret), ret, want);
		same("amdgpu", "a VSC SDP for PSR", of_amd(&psr, false, 2, &ret), ret, want);
	}
	// every depth
	for (i = 6; i <= 16; i += 2) {
		struct output o = outputs[0];
		char want[32];

		if (i == 14)
			continue;
		o.bpc = i;
		snprintf(want, sizeof(want), "format=rgb bpc=%u colorimetry", i);
		ok(!strncmp(of_i915(&o, OWN, 5, &ret), want, strlen(want)), "i915: the depth", "another", want);
		ok(!strncmp(of_amd(&o, false, 5, &ret), want, strlen(want)), "amdgpu: the depth", "another", want);
	}
	// an output that is off, and one without a pipe
	{
		struct intel_crtc_state off = {0};
		struct intel_crtc crtc = {.base.state = &off};
		struct dc_state current = {0};
		struct dc dc = {&current};
		struct amdgpu_device adev = {.dm.dc = &dc};
		struct dm_crtc_state none = {NULL};
		struct dc_stream_state stream = {{PIXEL_ENCODING_RGB, COLOR_DEPTH_888}, COLOR_SPACE_SRGB};
		struct dm_crtc_state lone = {&stream};
		struct drm_crtc a = {.dev = &adev, .state = &none}, b = {.dev = &adev, .state = &lone}, c = {.dev = &adev};
		struct seq_file m = {.private = &crtc};

		ok(i915_show(&m, NULL) == -ENODEV && !m.text[0] && !crtc.base.mutex.held, "i915: an output that is off", "a line", "ENODEV");
		m.private = &a;
		ok(amd_show(&m, NULL) == -ENODEV && !m.text[0] && !a.mutex.held, "amdgpu: a CRTC without a stream", "a line", "ENODEV");
		m.private = &b;
		ok(amd_show(&m, NULL) == -ENODEV && !m.text[0] && !b.mutex.held && !adev.dm.dc_lock.held,
		   "amdgpu: a stream that no pipe drives", "a line", "ENODEV");
		m.private = &c;
		ok(amd_show(&m, NULL) == -ENODEV && !m.text[0] && !c.mutex.held, "amdgpu: a CRTC without a state", "a line", "ENODEV");
	}
	ok(locked == unlocked && locked > 60, "every lock taken is given back", "not", "so");
	// the colorimetry of the AVI InfoFrame, every code of it, in a payload that ends where it does
	for (i = 0; i < 3 * 8; i++) {
		const u8 avi[13] = AVI(2, i / 8, i % 8, 0, 0);
		ok(!strcmp(drm_dvbridge_output_avi_colorimetry(avi, 13), cols[i / 8]), "the colorimetry of the AVI InfoFrame", "another", cols[i / 8]);
	}
	for (i = 0; i < 8; i++) {
		// (what is behind its end is not of the InfoFrame: P3 as in a cinema, if it were read)
		const u8 avi[14] = {2 << 5, 3 << 6, i << 4, 97, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 << 4};
		ok(!strcmp(drm_dvbridge_output_avi_colorimetry(avi, 13), ext[i]), "the extended colorimetry", "another", ext[i]);
	}
	for (i = 0; i < 16; i++) {
		const u8 avi[14] = {0, 3 << 6, 7 << 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, i << 4 | 0xf};
		ok(!strcmp(drm_dvbridge_output_avi_colorimetry(avi, 14), ace[i < 2 ? i : 2]), "the additional colorimetry", "another", ace[i < 2 ? i : 2]);
	}
	// its range: Q for RGB, YQ for YCbCr, each without the other
	for (i = 0; i < 64; i++) {
		static const char *const q[] = {"default", "limited", "full", "unknown"}, *const yq[] = {"limited", "full", "unknown", "unknown"};
		const u8 avi[5] = AVI(i >> 4, 0, 0, i & 3, (i >> 2) & 3);
		const char *want = i >> 4 ? yq[(i >> 2) & 3] : q[i & 3];
		ok(!strcmp(drm_dvbridge_output_avi_range(avi), want), "the range of the AVI InfoFrame", drm_dvbridge_output_avi_range(avi), want);
	}
	// a short buffer: what fits, with its end
	{
		struct drm_dvbridge_output o;
		char small[16];

		drm_dvbridge_output_init(&o, DRM_DVBRIDGE_OUTPUT_RGB, 8, false);
		ok(drm_dvbridge_output_line(&o, small, sizeof(small)) == 15 && !strcmp(small, "format=rgb bpc="), "a short buffer", small, "15 bytes");
		// packets too short to say anything
		drm_dvbridge_output_packet(&o, 0x82, (const u8[4]){0xff, 0xff, 0xff, 0xff}, 4);
		drm_dvbridge_output_packet(&o, 0x81, (const u8[3]){0x46, 0xd0, 0x00}, 3);
		drm_dvbridge_output_packet(&o, 0x87, NULL, 0);
		drm_dvbridge_output_packet(&o, 0x84, (const u8[5]){1, 1, 1, 1, 1}, 5);
		ok(!o.avi && !o.dolby && !o.hdr10plus && o.eotf == -1, "a packet too short", "taken", "left");
	}
	printf("checks %u failed %u\n", checks, failed);
	return failed ? 1 : 0;
}
