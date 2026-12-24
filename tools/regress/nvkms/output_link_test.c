// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// NV_OUTPUT_LINK (output_link.py): GetHadesOutputLink() of the patched NVKMS, with nvkms-hades.h and the API of the same
// tree, run on heads put together here. NVKMS is the open one (615 and later), or with -DLEGACY that of 580.
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "nvkms-api.h"
#include "nvkms-hades.h"

#define HzToKHz(hz) ((hz) / 1000)
#define MAX_HEADS 4

enum {
	NVKMS_PROTOCOL_DAC_RGB,
	NVKMS_PROTOCOL_SOR_SINGLE_TMDS_A,
	NVKMS_PROTOCOL_SOR_SINGLE_TMDS_B,
	NVKMS_PROTOCOL_SOR_DUAL_TMDS,
	NVKMS_PROTOCOL_SOR_DP_A,
	NVKMS_PROTOCOL_SOR_DP_B,
	NVKMS_PROTOCOL_SOR_HDMI_FRL
};
enum { NVKMS_HDR_INFOFRAME_STATE_TRANSITIONING, NVKMS_HDR_INFOFRAME_STATE_DISABLED, NVKMS_HDR_INFOFRAME_STATE_ENABLED };

typedef struct {
	NvU64 pixelClockHz;	// (615: in Hz)
	NvU32 pixelClock;	// (580: in kHz)
	int yuv420Mode, protocol;
} NVHwModeTimingsEvo;

typedef struct {
	NVHwModeTimingsEvo timings;
	struct {
		NvU32 frlRate;
	} hdmiFrlConfig;
	struct {
		int state;
		enum NvKmsInfoFrameEOTF eotf;
	} hdrInfoFrame;
#if !defined(LEGACY)
	struct NvKmsHdmiVsifMetadata hdmiVsifMetadata;
#endif
} NVDispHeadStateEvoRec;

typedef struct {
	NVDpyIdList activeDpys;
	struct {
		struct {
			int format;
			NvU32 bpc;
			enum NvKmsDpyAttributeColorRangeValue range;
			enum NvKmsOutputColorimetry colorimetry;
		} color;
	} attributes;
	struct {
		NvBool hdTimings;
#if defined(LEGACY)
		struct NvKmsHdmiVsifMetadata hdmiVsifMetadata, hdr10PlusVsif;
#endif
	} infoFrame;
} NVDispApiHeadStateEvoRec;

typedef struct {
	NVDispApiHeadStateEvoRec apiHeadState[MAX_HEADS];
	NVDispHeadStateEvoRec headState[MAX_HEADS];
	NvU32 primary;
} NVDispEvoRec;

typedef struct {
	const NVDispEvoRec *pDispEvo;
	NvU32 apiHead;
} NVDpyEvoRec;

static NvU32 nvGetPrimaryHwHead(const NVDispEvoRec *d, NvU32 apiHead)
{
	(void)apiHead;
	return d->primary;
}

#include "output_link.inc"

#if defined(LEGACY)
#define FORMAT(x) NV_KMS_DPY_ATTRIBUTE_CURRENT_COLOR_SPACE_##x
#else
#define FORMAT(x) NV_KMS_DPY_ATTRIBUTE_CURRENT_COLOR_FORMAT_##x
#endif

static unsigned int checks, failed;

static void ok(int good, const char *what, unsigned long long got, unsigned long long want)
{
	checks++;
	if (good)
		return;
	failed++;
	printf("FAILED %s: %#llx, not %#llx\n", what, got, want);
}

enum { FULL, LIMITED };
enum { NONE, STANDARD, LOWLATENCY, HDMI14B, VIC, PLUS };
enum { OFF, GOING, ON };

static const NvU8 vsifs[][27] = {
	{0}, {0x46, 0xd0, 0x00, 0x02}, {0x46, 0xd0, 0x00, 0x03}, {0x03, 0x0c, 0x00, 0x20, 0x03}, {0x03, 0x0c, 0x00, 0x20, 0x03},
	{0x8b, 0x84, 0x90, 0x01, 0x40}
};
static const NvU32 sizes[] = {0, 27, 27, 24, 5, 27};

static const struct head {
	const char *name;
	int protocol;
	NvU32 khz;
	int sw420;
	int format;
	NvU32 bpc;
	int range;
	enum NvKmsOutputColorimetry colorimetry;
	NvBool hd;
	int hdr;
	enum NvKmsInfoFrameEOTF eotf;
	int vsif;
	// 1 TMDS, 2 scrambled, 3 FRL, 4 DisplayPort; the FRL rate; the format; 1 none, 2 601, 3 709, 4 2020; limited; 1 SDR, 2 gamma,
	// 3 PQ, 4 HLG, 5 HDR10+, 6 DV
	NvU32 link, rate, fmt, named, limited, signal;
} heads[] = {
#define TMDS NVKMS_PROTOCOL_SOR_SINGLE_TMDS_A
#define FRL NVKMS_PROTOCOL_SOR_HDMI_FRL
#define DP NVKMS_PROTOCOL_SOR_DP_A
#define DEF NVKMS_OUTPUT_COLORIMETRY_DEFAULT
#define C2020 NVKMS_OUTPUT_COLORIMETRY_BT2100
#define SDR NVKMS_INFOFRAME_EOTF_SDR_GAMMA
#define PQ NVKMS_INFOFRAME_EOTF_ST2084
	{"the menus, RGB in full range", TMDS, 594000, 0, FORMAT(RGB), 8, FULL, DEF, 1, OFF, SDR, NONE, 2, 0, 0, 1, 0, 1},
	{"RGB in limited range", TMDS, 297000, 0, FORMAT(RGB), 8, LIMITED, DEF, 1, OFF, SDR, NONE, 1, 0, 0, 1, 1, 1},
	{"YCbCr 4:4:4 of a video of today", TMDS, 148500, 0, FORMAT(YCbCr444), 8, LIMITED, DEF, 1, OFF, SDR, NONE, 1, 0, 1, 3, 1, 1},
	{"YCbCr 4:4:4 at 576p", TMDS, 27000, 0, FORMAT(YCbCr444), 8, LIMITED, DEF, 0, OFF, SDR, NONE, 1, 0, 1, 2, 1, 1},
	{"BT.601 asked for in high definition", TMDS, 148500, 0, FORMAT(YCbCr422), 8, LIMITED, NVKMS_OUTPUT_COLORIMETRY_BT601, 1, OFF, SDR, NONE, 1, 0, 2, 2, 1, 1},
	{"BT.709 asked for at 576p", TMDS, 27000, 0, FORMAT(YCbCr422), 8, LIMITED, NVKMS_OUTPUT_COLORIMETRY_BT709, 0, OFF, SDR, NONE, 1, 0, 2, 3, 1, 1},
	{"HDR10 in RGB at 10 bits", FRL, 594000, 0, FORMAT(RGB), 10, FULL, C2020, 1, ON, PQ, NONE, 3, 6, 0, 4, 0, 3},
	{"HDR10 in YCbCr 4:2:2 at 12 bits", TMDS, 594000, 0, FORMAT(YCbCr422), 12, LIMITED, C2020, 1, ON, PQ, NONE, 2, 0, 2, 4, 1, 3},
	{"HLG", FRL, 594000, 0, FORMAT(RGB), 10, FULL, C2020, 1, ON, NVKMS_INFOFRAME_EOTF_HLG, NONE, 3, 6, 0, 4, 0, 4},
	{"HDR with a traditional gamma", FRL, 594000, 0, FORMAT(RGB), 10, FULL, C2020, 1, ON, NVKMS_INFOFRAME_EOTF_HDR_GAMMA, NONE, 3, 6, 0, 4, 0, 2},
	{"SDR told as such in the HDR InfoFrame", TMDS, 297000, 0, FORMAT(RGB), 8, FULL, DEF, 1, ON, SDR, NONE, 1, 0, 0, 1, 0, 1},
	{"HDR10 left a moment ago", TMDS, 594000, 0, FORMAT(RGB), 8, FULL, DEF, 1, GOING, PQ, NONE, 2, 0, 0, 1, 0, 1},
	{"HDR10+", FRL, 594000, 0, FORMAT(RGB), 10, FULL, C2020, 1, ON, PQ, PLUS, 3, 6, 0, 4, 0, 5},
	{"HDR10+ over DisplayPort", DP, 594000, 0, FORMAT(RGB), 10, FULL, C2020, 1, ON, PQ, PLUS, 4, 0, 0, 4, 0, 5},
	{"the metadata of HDR10+ after HDR", TMDS, 594000, 0, FORMAT(RGB), 8, FULL, DEF, 1, OFF, PQ, PLUS, 2, 0, 0, 1, 0, 1},
	{"Dolby Vision, the Standard tunnel", TMDS, 297000, 0, FORMAT(RGB), 8, FULL, DEF, 1, OFF, SDR, STANDARD, 1, 0, 0, 1, 0, 6},
	{"Dolby Vision, the HDR InfoFrame still on", TMDS, 297000, 0, FORMAT(RGB), 8, FULL, DEF, 1, ON, PQ, STANDARD, 1, 0, 0, 1, 0, 6},
	{"Dolby Vision, the Low-Latency tunnel", TMDS, 297000, 0, FORMAT(RGB), 8, FULL, DEF, 1, OFF, SDR, LOWLATENCY, 1, 0, 0, 4, 0, 6},
	{"the Low-Latency InfoFrame on a head that is not its tunnel", TMDS, 297000, 0, FORMAT(RGB), 10, FULL, DEF, 1, OFF, SDR, LOWLATENCY, 2, 0, 0, 1, 0, 6},
	{"Dolby Vision with the signal of HDMI 1.4b", TMDS, 297000, 0, FORMAT(RGB), 8, FULL, DEF, 1, OFF, SDR, HDMI14B, 1, 0, 0, 1, 0, 6},
	{"the HDMI_VIC of a mode", TMDS, 297000, 0, FORMAT(RGB), 8, FULL, DEF, 1, OFF, SDR, VIC, 1, 0, 0, 1, 0, 1},
	{"an InfoFrame of Dolby Vision on DisplayPort, which does not go out", DP, 594000, 0, FORMAT(RGB), 8, FULL, DEF, 1, OFF, SDR, STANDARD, 4, 0, 0, 1, 0, 1},
	{"YCbCr 4:2:0 made by NVKMS", TMDS, 297000, 1, FORMAT(RGB), 8, LIMITED, DEF, 1, OFF, SDR, NONE, 1, 0, 3, 3, 1, 1},
};

static void vsif(struct NvKmsHdmiVsifMetadata *m, int which)
{
	memset(m, 0, sizeof(*m));
	m->payloadSize = sizes[which];
	memcpy(m->payload, vsifs[which], sizeof(vsifs[which]));
}

int main(void)
{
	unsigned int i;
	NvBool good;
	NvS64 value;

	for (i = 0; i < sizeof(heads) / sizeof(heads[0]); i++) {
		const struct head *h = &heads[i];
		static NVDispEvoRec d;
		NVDpyEvoRec dpy = {&d, 2};
		NVDispApiHeadStateEvoRec *a = &d.apiHeadState[2];
		NVDispHeadStateEvoRec *s = &d.headState[1];
		const NvU32 want = h->link | h->rate << 8 | h->fmt << 16 | h->named << 24 | h->limited << 27 | h->signal << 28;

		// every other head is one of HLG in Dolby Vision
		memset(&d, 0xff, sizeof(d));
		memset(a, 0, sizeof(*a));
		memset(s, 0, sizeof(*s));
		d.primary = 1;
		a->activeDpys = nvAddDpyIdToEmptyDpyIdList(nvNvU32ToDpyId(1));
		a->attributes.color.format = h->format;
		a->attributes.color.bpc = h->bpc;
		a->attributes.color.range = h->range ? NV_KMS_DPY_ATTRIBUTE_COLOR_RANGE_LIMITED : NV_KMS_DPY_ATTRIBUTE_COLOR_RANGE_FULL;
		a->attributes.color.colorimetry = h->colorimetry;
		a->infoFrame.hdTimings = h->hd;
		s->timings.pixelClockHz = h->khz * 1000ull;
		s->timings.pixelClock = h->khz;
		s->timings.protocol = h->protocol;
		s->timings.yuv420Mode = h->sw420 ? NV_YUV420_MODE_SW : NV_YUV420_MODE_NONE;
		s->hdmiFrlConfig.frlRate = 6;
		s->hdrInfoFrame.state = h->hdr == ON ? NVKMS_HDR_INFOFRAME_STATE_ENABLED : h->hdr == GOING ? NVKMS_HDR_INFOFRAME_STATE_TRANSITIONING : NVKMS_HDR_INFOFRAME_STATE_DISABLED;
		s->hdrInfoFrame.eotf = h->eotf;
#if defined(LEGACY)
		vsif(&a->infoFrame.hdmiVsifMetadata, h->vsif == PLUS ? NONE : h->vsif);
		vsif(&a->infoFrame.hdr10PlusVsif, h->vsif == PLUS ? PLUS : NONE);
#else
		vsif(&s->hdmiVsifMetadata, h->vsif);
#endif
		good = GetHadesOutputLink(&dpy, &value);
		ok(good && value == want, h->name, value, want);
		// (the property of nvidia-drm has 32 bits, and what Kodi of Hades 2.0 reads of it is where it was)
		ok(value >= 0 && !((unsigned long long)value >> 31), "it fits in the property", value, 0);
		// and nothing of a head that is off, or without a display
		s->timings.pixelClockHz = s->timings.pixelClock = 0;
		good = GetHadesOutputLink(&dpy, &value);
		ok(good && value == 0, "a head that is off", value, 0);
		dpy.apiHead = NV_INVALID_HEAD;
		value = -1;
		good = GetHadesOutputLink(&dpy, &value);
		ok(good && value == 0, "a display without a head", value, 0);
	}
	printf("checks %u failed %u\n", checks, failed);
	return failed ? 1 : 0;
}
