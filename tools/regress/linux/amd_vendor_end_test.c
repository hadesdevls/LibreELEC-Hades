// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The end of Dolby Vision and of 3D said to the display on amdgpu (linux-9844-x; amd_vendor_end.py, run-linux.sh stage
// vendorend). What fills the vendor packet of a stream is the driver's own, cut out of its sources: the packers of
// drivers/video/hdmi.c, mod_build_hf_vsif_infopacket() of DC, and in amdgpu_dm the part of create_stream_for_sink(), the
// one of amdgpu_dm_dvbridge_fill_stream() and the ALLM update of every flip. Here are the commits that go from one stream
// to the next, what DC sends of them (all of it on a new timing; on the same one, only what the driver names), and a
// display that does not take a silence for an end.
#include <errno.h>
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
typedef int64_t s64;
typedef uint8_t __u8;
typedef uint16_t __u16;
typedef uint32_t __u32;
struct device;
#define __packed __attribute__((packed))
#define BIT(n) (1u << (n))
#define EXPORT_SYMBOL(x)
#define EXPORT_IF_KUNIT(x)
#define ASSERT(x) do { if (!(x)) abort(); } while (0)
#include "hdmi.h"
#include "video.inc"

#define DRM_MODE_FLAG_3D_FRAME_PACKING (1 << 14)
#define DRM_MODE_FLAG_3D_TOP_AND_BOTTOM (7 << 14)
#define DRM_MODE_FLAG_3D_SIDE_BY_SIDE_HALF (8 << 14)

struct dc_info_packet {
	bool valid;
	u8 hb0, hb1, hb2, hb3, sb[32];
};
enum dc_timing_3d_format {
	TIMING_3D_FORMAT_NONE, TIMING_3D_FORMAT_HW_FRAME_PACKING, TIMING_3D_FORMAT_SW_FRAME_PACKING,
	TIMING_3D_FORMAT_SIDE_BY_SIDE, TIMING_3D_FORMAT_SBS_SW_PACKED, TIMING_3D_FORMAT_TOP_AND_BOTTOM,
	TIMING_3D_FORMAT_TB_SW_PACKED,
};
enum { VIEW_3D_FORMAT_NONE };
enum { SIGNAL_TYPE_HDMI_TYPE_A = 8, SIGNAL_TYPE_HDMI_FRL = 9 };
enum { COLOR_DEPTH_UNDEFINED, COLOR_DEPTH_666, COLOR_DEPTH_888, COLOR_DEPTH_101010, COLOR_DEPTH_121212,
       COLOR_DEPTH_141414, COLOR_DEPTH_161616 };
enum { VRR_STATE_UNSUPPORTED, VRR_STATE_ACTIVE_VARIABLE = 3, VRR_STATE_ACTIVE_FIXED = 4 };
#define HF_VSIF_VERSION 1
struct dc_sink { int which; };
struct dc_stream_state {
	struct dc_sink *sink;
	int signal, view_format;
	bool byte_tunnel;
	struct {
		u32 h_total, v_total, hdmi_vic, vic;
		int timing_3d_format, display_color_depth;
	} timing;
	struct dc_info_packet vsp_infopacket, hdr_static_metadata;
};
static bool amdgpu_dm_hdmi_3d_tab_ext_data;
struct connector { const char *name; };
#define drm_warn_once(...) ((void)0)
#define drm_dbg_driver(...) ((void)0)

#include "amd.inc"

static unsigned int checks, failed;
static const char *where = "";

static void check(bool ok, const char *what)
{
	checks++;
	if (!ok) {
		failed++;
		printf("FAILED %s: %s\n", where, what);
	}
}

/* the part of create_stream_for_sink() */
static void made(struct dc_stream_state *stream, struct dc_stream_state *old_stream, u32 stereo)
{
	const struct connector c = {"HDMI-A-1"}, *connector = &c;
	void *dev = NULL;

	(void)dev;
	(void)connector;
#include "create.inc"
}

/* the one of amdgpu_dm_dvbridge_fill_stream() */
static int tunnel(struct dc_stream_state *stream, bool low_latency, bool hdmi14b, bool hdr10t, u8 vic)
{
	u8 buf[HDMI_INFOFRAME_SIZE(DOLBY_VENDOR)];
	struct hdmi_dolby_hdmi14b_infoframe dv14;
	struct hdmi_dolby_vendor_infoframe dv;
	const bool pcon = false;
	ssize_t len;
	int ret;

#include "fill.inc"
	stream->timing.vic = vic;
	stream->timing.hdmi_vic = 0;
	stream->byte_tunnel = true;
	return 0;
}

/* the ALLM update of a flip: whether the packet goes out again */
static bool flip(struct dc_stream_state *new_stream, bool vrr, bool sink_takes_allm)
{
	struct { int state; } vrr_params = {vrr ? VRR_STATE_ACTIVE_VARIABLE : VRR_STATE_UNSUPPORTED};
	struct { struct { struct { struct { bool allm; } hdmi; } display_info; } base; } a = {{{{sink_takes_allm}}}}, *aconn = &a;
	struct { bool freesync_vrr_info_changed; struct { struct { struct { int id; } base; } *crtc; } base; } st = {0},
		*new_crtc_state = &st;

#include "flip.inc"
	return st.freesync_vrr_info_changed;
}

/* ---------------------------------------------------------------------------------------- the output and the display */
enum kind { SDR, SDR_VIC, STANDARD, LOW_LATENCY, HDMI14B, HDR10T, SIDE_BY_SIDE, TOP_BOTTOM, FRAME_PACKING };
static const char *const names[] = {"SDR", "a 4K mode with an HDMI VIC", "Dolby Vision", "Dolby Vision Low-Latency",
	"Dolby Vision as HDMI 1.4b has it", "HDR over the tunnel", "3D side by side", "3D top and bottom", "frame packing"};
enum tv { TV_2D, TV_DOLBY, TV_3D };

static struct dc_sink lg = {1}, other = {2};
static struct dc_stream_state streams[2], *now;
static struct dc_info_packet encoder;
static enum tv tv;
static const char *said;

static void reads(void)
{
	const u8 *p = &encoder.sb[1];

	if (!encoder.valid)
		return; /* it does not read a silence */
	check(encoder.hb0 == 0x81 && encoder.hb1 == 1, "a vendor InfoFrame of version 1");
	{
		u8 sum = encoder.hb0 + encoder.hb1 + encoder.hb2;
		int i;

		for (i = 0; i <= encoder.hb2; i++)
			sum += encoder.sb[i];
		check(sum == 0, "its checksum");
	}
	if (p[0] == 0x46 && p[1] == 0xd0 && p[2] == 0x00) {
		if (p[3] & 2)
			tv = TV_DOLBY;
		else if (tv == TV_DOLBY)
			tv = TV_2D;
	} else if (p[0] == 0x03 && p[1] == 0x0c && p[2] == 0x00) {
		if (encoder.hb2 == 24)
			tv = TV_DOLBY;
		else if (p[3] >> 5 == 2)
			tv = TV_3D;
		else
			tv = TV_2D;
	} else {
		tv = TV_2D;
	}
}

static bool is_tunnel(enum kind k)
{
	return k >= STANDARD && k <= HDR10T;
}

/* a commit that makes a new stream; new_timing: DC programs all of it */
static void commit(enum kind k, bool new_timing, struct dc_sink *sink)
{
	static enum kind before;
	struct dc_stream_state *old = now, *s = &streams[now == &streams[0]];
	bool sent;

	memset(s, 0, sizeof(*s));
	s->sink = sink;
	s->signal = SIGNAL_TYPE_HDMI_TYPE_A;
	s->timing.h_total = 4400;
	s->timing.v_total = 2250;
	s->timing.display_color_depth = COLOR_DEPTH_888;
	s->timing.hdmi_vic = k == SDR_VIC ? 3 : 0;
	made(s, old, k == SIDE_BY_SIDE ? DRM_MODE_FLAG_3D_SIDE_BY_SIDE_HALF : k == TOP_BOTTOM ? DRM_MODE_FLAG_3D_TOP_AND_BOTTOM :
	     k == FRAME_PACKING ? DRM_MODE_FLAG_3D_FRAME_PACKING : 0);
	if (is_tunnel(k))
		check(tunnel(s, k == LOW_LATENCY, k == HDMI14B, k == HDR10T, 97) == 0, "the tunnel is made");
	/* amdgpu_dm_commit_planes(): what goes with the update where DC keeps the pipe */
	sent = !old || new_timing || (k != before && (is_tunnel(k) || is_tunnel(before))) ||
	       amdgpu_dm_stereo_vsif_changed(old, s);
	if (!old || new_timing || amdgpu_dm_stereo_vsif_changed(old, s))
		said = old && amdgpu_dm_stereo_vsif_changed(old, s) ? amdgpu_dm_signal_ended_name(old, s) : NULL;
	else
		said = NULL;
	if (sent)
		encoder = s->vsp_infopacket;
	check(!memcmp(&encoder, &s->vsp_infopacket, sizeof(encoder)), "the encoder sends the packet of the stream");
	before = k;
	now = s;
	reads();
}

static void flips(int n, bool vrr, bool allm)
{
	while (n--)
		if (flip(now, vrr, allm))
			encoder = now->vsp_infopacket;
	check(!memcmp(&encoder, &now->vsp_infopacket, sizeof(encoder)), "a flip: the encoder sends the packet of the stream");
	reads();
}

static void plug(void)
{
	now = NULL;
	memset(&encoder, 0, sizeof(encoder));
	tv = TV_2D;
}

static bool dolby_over(void)
{
	static const u8 over[27] = {0x46, 0xd0};

	return encoder.valid && encoder.hb2 == 27 && !memcmp(&encoder.sb[1], over, 27);
}

static bool no_format(void)
{
	static const u8 over[4] = {0x03, 0x0c, 0x00, 0x00};

	return encoder.valid && (encoder.hb2 == 4 || encoder.hb2 == 5) && !memcmp(&encoder.sb[1], over, 4) && !encoder.sb[5];
}

static void ends(enum kind k, bool new_timing)
{
	const bool dolby = k == STANDARD || k == LOW_LATENCY;
	const enum tv in = k >= SIDE_BY_SIDE ? TV_3D : TV_DOLBY;
	const char *name = k >= SIDE_BY_SIDE ? "3D" : "Dolby Vision";
	char text[160];
#define OVER() (dolby ? dolby_over() : no_format())

	snprintf(text, sizeof(text), "%s, %s", names[k], new_timing ? "another timing after it" : "the same timing after it");
	where = text;
	plug();
	commit(SDR, true, &lg);
	flips(2, false, true);
	check(!encoder.valid && !said, "before: no vendor InfoFrame");
	commit(k, new_timing, &lg);
	check(tv == in && !said, "the display enters");
	flips(3, false, true);
	check(tv == in && !OVER(), "a flip leaves its InfoFrame");
	commit(SDR, new_timing, &lg);
	check(OVER() && tv == TV_2D, "its end is said, and the display leaves");
	check(said && !strcmp(said, name), "the log says the end of what");
	flips(5, false, true);
	check(OVER(), "a flip leaves it");
	commit(SDR, true, &lg);
	flips(2, false, false);
	check(OVER() && !said, "it goes on in the next mode, and the log does not repeat it");
	/* again */
	commit(k, new_timing, &lg);
	flips(1, false, true);
	check(tv == in, "again: the display enters");
	commit(SDR, new_timing, &lg);
	check(OVER() && tv == TV_2D && said, "again: its end is said again");
	/* into a mode that has a vendor InfoFrame of its own */
	commit(k, new_timing, &lg);
	commit(SDR_VIC, true, &lg);
	check(tv == TV_2D && encoder.valid && encoder.sb[4] == 1 << 5 && encoder.sb[5] == 3, "a 4K mode has its HDMI VIC there");
	flips(2, false, true);
	check(encoder.sb[4] == 1 << 5, "and keeps it");
	commit(SDR, true, &lg);
	flips(1, false, true);
	check(!encoder.valid, "and after it nothing is left to say");
	/* ALLM takes the slot, and nothing comes after it */
	commit(k, new_timing, &lg);
	flips(1, true, true);
	check(tv == in, "ALLM does not take the slot of the signal");
	commit(SDR, new_timing, &lg);
	flips(2, true, false);
	check(OVER(), "a display without ALLM goes on being told");
	flips(2, true, true);
	check(encoder.valid && encoder.sb[1] == 0xd8 && tv == TV_2D, "ALLM takes the slot after it");
	flips(2, false, true);
	check(!encoder.valid, "and after ALLM nothing is left to say");
	/* another display */
	commit(k, new_timing, &lg);
	commit(SDR, true, &other);
	check(dolby ? !encoder.valid : no_format(), "another display is told nothing of Dolby Vision");
	/* HDR over the tunnel, which leaves the slot free */
	plug();
	commit(k, new_timing, &lg);
	commit(HDR10T, new_timing, &lg);
	flips(2, false, true);
	check(dolby ? dolby_over() : !encoder.valid, "HDR over the tunnel: the end of Dolby Vision, and no other InfoFrame");
	commit(SDR, new_timing, &lg);
	flips(2, false, true);
	check(dolby ? dolby_over() : !encoder.valid, "and after it the same");
	/* from one to the other */
	commit(k, new_timing, &lg);
	commit(k >= SIDE_BY_SIDE ? STANDARD : SIDE_BY_SIDE, true, &lg);
	check(tv == (k >= SIDE_BY_SIDE ? TV_DOLBY : TV_3D) && !said, "from Dolby Vision to 3D or back: that of the new one");
	commit(SDR, true, &lg);
	check(tv == TV_2D && (k >= SIDE_BY_SIDE ? dolby_over() : no_format()), "and the end of the new one");
}

int main(void)
{
	static const enum kind kinds[] = {STANDARD, LOW_LATENCY, HDMI14B, SIDE_BY_SIDE, TOP_BOTTOM, FRAME_PACKING};
	unsigned int i;

	where = "never in Dolby Vision nor in 3D";
	for (i = 0; i < 2; i++) {
		plug();
		commit(SDR, true, &lg);
		flips(3, false, true);
		commit(SDR, i, &lg);
		flips(3, false, true);
		check(!encoder.valid && !said, "no vendor InfoFrame");
		commit(HDR10T, i, &lg);
		flips(3, false, true);
		check(!encoder.valid, "HDR over the tunnel: none");
		commit(SDR, i, &lg);
		flips(3, false, true);
		check(!encoder.valid && !said, "nor after it");
		commit(SDR_VIC, true, &lg);
		flips(3, false, true);
		check(encoder.valid && encoder.sb[4] == 1 << 5, "a 4K mode has its HDMI VIC");
		commit(SDR, true, &lg);
		flips(3, true, true);
		check(encoder.valid && encoder.sb[1] == 0xd8, "ALLM while VRR runs");
		flips(3, false, true);
		check(!encoder.valid && !said, "and nothing after it");
	}
	for (i = 0; i < 2 * sizeof(kinds) / sizeof(kinds[0]); i++)
		ends(kinds[i / 2], i & 1);
	printf("checks %u failed %u\n", checks, failed);
	return failed != 0;
}
