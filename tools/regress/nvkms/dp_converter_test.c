/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Dolby Vision through an active DisplayPort to HDMI converter, the part of NVKMS (run-nvkms.sh, stage dpconverter): all of
 * nvkms-hdmi.c as it is, which builds the AVI InfoFrame, and what dp_converter.py cuts out of nvkms-dpy.c, nvkms-hw-flip.c
 * and nvkms-attributes.c. In place of the GPU, its InfoFrame slots; the common header of i915 and amdgpu
 * (drm_dvbridge_pcon.h) says how the same InfoFrame goes in theirs.
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nvkms-hdmi.c"

static unsigned checks, failed;
static const char *where = "";

static void check(int ok, const char *what)
{
    checks++;
    if (!ok) {
        failed++;
        printf("FAIL: %s: %s\n", where, what);
    }
}

/* the common header, as run-linux.sh builds it (its types are those of stdint.h here) */
typedef NvU8 u8;
#include "drm_dvbridge_pcon.h"

static NVDevEvoRec *dev;
static NVDispEvoRec *disp;
static NVDpyEvoRec *dpy;
static NVConnectorEvoRec *connector;
static NVDispApiHeadStateEvoRec *api;
static NVDispHeadStateEvoRec *head0;

/* ------------------------------------------------------------------------------------------------ the GPU */
struct Packet {
    int on, writes;
    NvU32 len;
    NvU8 bytes[64];
};
static struct Packet slot[NVHDMIPKT_INVALID_PKT_TYPE + 1], hdmiAvi;
static int refuse = -1; /* this one takes no packet */
static int lines, warnings;
static char lastLine[512];

static NVHDMIPKT_RESULT Put(NVHDMIPKT_TYPE type, NvU32 len, const NvU8 *p)
{
    if ((int)type == refuse) {
        return NVHDMIPKT_FAIL;
    }
    slot[type].on = 1;
    slot[type].writes++;
    slot[type].len = len;
    memcpy(slot[type].bytes, p, len > 64 ? 64 : len);
    return NVHDMIPKT_SUCCESS;
}
NVHDMIPKT_RESULT NvHdmiPkt_PacketCtrl(NvHdmiPkt_Handle h, NvU32 sd, NvU32 id, NvU32 head, NVHDMIPKT_TYPE type,
                                      NVHDMIPKT_TC tc)
{
    slot[type].on = 0;
    return NVHDMIPKT_SUCCESS;
}
NVHDMIPKT_RESULT NvHdmiPkt_SetupAdvancedInfoframe(NvHdmiPkt_Handle h, NvU32 sd, NvU32 head, NVHDMIPKT_TYPE type,
                                                  ADVANCED_INFOFRAME const *p)
{
    if (connector->pDpLibConnector) { /* (an HDMI head sends its own ones otherwise) */
        check(p->runMode == INFOFRAME_CTRL_RUN_MODE_ALWAYS && p->location == INFOFRAME_CTRL_LOC_VBLANK,
              "sent every frame, in the vertical blanking");
    }
    return Put(type, p->packetLen, p->pPacket);
}
NVHDMIPKT_RESULT NvHdmiPkt_PacketWrite(NvHdmiPkt_Handle h, NvU32 sd, NvU32 id, NvU32 head, NVHDMIPKT_TYPE type,
                                       NVHDMIPKT_TC tc, NvU32 len, NvU8 const *const p)
{
    check(tc == NV_HADES_HDR10PLUS_DP_SDP_TC, "sent every frame, without the checksum of an HDMI InfoFrame");
    return Put(type, len, p);
}
static void Send(const NVDispEvoRec *pDispEvo, const NvU32 head, const NvEvoInfoFrameTransmitControl *ctrl,
                 const NVT_INFOFRAME_HEADER *pHeader, const NvU32 size, NvBool needChecksum)
{
    if (pHeader->type == NVT_INFOFRAME_TYPE_VIDEO) {
        /* as NVKMS puts it in the slot of an HDMI head: type, version, length, checksum, payload */
        const NvU8 *p = (const NvU8 *)pHeader;

        memset(&hdmiAvi, 0, sizeof(hdmiAvi));
        hdmiAvi.on = 1;
        hdmiAvi.len = 4 + p[2];
        hdmiAvi.bytes[0] = 0x82;
        hdmiAvi.bytes[1] = p[1];
        hdmiAvi.bytes[2] = p[2];
        memcpy(&hdmiAvi.bytes[4], p + 3, p[2]);
    }
}
static void Disable(const NVDispEvoRec *pDispEvo, const NvU32 head, const NvEvoInfoFrameTransmitControl *ctrl,
                    const NvU8 type) { }
void nvHadesEvo1SendHdmiGenericInfoFrame(const NVDispEvoRec *pDispEvo, const NvU32 head,
                                         const NVT_INFOFRAME_HEADER *pHeader, const NvU32 size) { }
NvBool nvDpyIsHDRCapable(const NVDpyEvoRec *pDpyEvo) { return TRUE; }
void nvHadesLogHdmiPacket(const NVDispEvoRec *pDispEvo, const NvU32 head, const NvU32 s, const NvU32 name,
                          const NvU8 *pPacket, const NvU32 packetLen, const NvU32 pb1) { }
void nvDpyAssignSDRInfoFramePayload(NVT_HDR_INFOFRAME_PAYLOAD *p) { memset(p, 0, sizeof(*p)); }
void nvEvoLogDisp(const NVDispEvoRec *pDispEvo, NVEvoLogType type, const char *fmt, ...)
{
    va_list ap;

    lines++;
    warnings += type == EVO_LOG_WARN;
    va_start(ap, fmt);
    vsnprintf(lastLine, sizeof(lastLine), fmt, ap);
    va_end(ap);
}
void *nvkms_memcpy(void *d, const void *s, size_t n) { return memcpy(d, s, n); }
void *nvkms_memset(void *d, NvU8 c, size_t n) { return memset(d, c, n); }
NvBool nvkms_hades_avi_underscan(void) { return FALSE; }

/* ------------------------------------------------------------------------------------------------ a head */
NVDpyEvoPtr nvGetDpyEvoFromDispEvo(const NVDispEvoRec *pDispEvo, NVDpyId id) { return dpy; }

#include "dp_converter.inc"

static const NvU8 STANDARD[27] = {0x46, 0xD0, 0x00, 0x02, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88, 0x99, 0xaa};
static const NvU8 LOW_LATENCY[27] = {0x46, 0xD0, 0x00, 0x03};
static const NvU8 HDMI14B[24] = {0x03, 0x0C, 0x00};
static const NvU8 HDR10PLUS[27] = {0x8B, 0x84, 0x90, 0x40};
static const NvU8 OVER[27] = {0x46, 0xD0, 0x00, 0x00};

/* the DPCD of a converter that declares itself: revision 1.4, a branch device of the HDMI type */
static const struct NvHadesDpConverter BRANCH = {
    .caps = {0x14, 0x1e, 0x84, 0x80, 0x01, 0x11, 0x01, 0x81}, .ports = {0x0b, 0x78, 0x00, 0x00},
    .id = {0x00, 0x1c, 0xf8, '1', '7', '5', 'I', 'X', 0, 0x10, 7, 3},
    .flags = NV_HADES_DP_CONVERTER_READ | NV_HADES_DP_CONVERTER_CONTROL_READ | NV_HADES_DP_CONVERTER_SST |
             NV_HADES_DP_CONVERTER_PACKETS};

enum Gpu { AD10X, BLACKWELL, TURING };

static void Plug(enum Gpu gpu)
{
    static NVEvoHAL hal = {.SendHdmiInfoFrame = Send, .DisableHdmiInfoFrame = Disable};

    free(dev); free(disp); free(dpy); free(connector);
    dev = calloc(1, sizeof(*dev)); disp = calloc(1, sizeof(*disp));
    dpy = calloc(1, sizeof(*dpy)); connector = calloc(1, sizeof(*connector));
    dev->hal = &hal;
    dev->caps.supportsGenericSharedInfoFrames = gpu == BLACKWELL;
    dev->dispClass = gpu == AD10X ? NVC770_DISPLAY : 0;
    dev->head[0].numLayers = 2;
    disp->pDevEvo = dev;
    connector->pDispEvo = disp;
    connector->type = NVKMS_CONNECTOR_TYPE_DP;
    connector->signalFormat = NVKMS_CONNECTOR_SIGNAL_FORMAT_DP;
    connector->pDpLibConnector = (NVDPLibConnectorPtr)connector;
    connector->legacyType = NV0073_CTRL_SPECIFIC_OR_TYPE_SOR;
    dpy->pDispEvo = disp;
    dpy->pConnectorEvo = connector;
    dpy->apiHead = 0;
    dpy->hadesDpConverter = BRANCH;
    dpy->parsedEdid.valid = TRUE;
    dpy->parsedEdid.info.ext861.revision = NVT_CEA861_REV_F;
    dpy->parsedEdid.info.ext861.total_vsdb = 1;
    dpy->parsedEdid.info.ext861.vsdb[0].ieee_id = NVT_CEA861_HDMI_IEEE_ID;
    dpy->parsedEdid.info.ext861.valid.dv_static_metadata = 1;
    dpy->parsedEdid.info.ext861.valid.VCDB = 1;
    dpy->parsedEdid.info.ext861.video_capability = NVT_CEA861_VCDB_QS_MASK; /* as an LG C5: it takes the range that is said */
    dpy->parsedEdid.info.ext861.total_svd = 1;
    dpy->parsedEdid.info.ext861.video[0] = 93;
    dpy->parsedEdid.info.hdmiForumInfo.uhd_vic = 1;
    dpy->parsedEdid.info.hdmiForumInfo.scdc_present = 1;
    api = &disp->apiHeadState[0];
    api->attributes.color.format = NV_KMS_DPY_ATTRIBUTE_CURRENT_COLOR_FORMAT_RGB;
    api->attributes.color.bpc = NV_KMS_DPY_ATTRIBUTE_CURRENT_COLOR_BPC_8;
    api->attributes.color.range = NV_KMS_DPY_ATTRIBUTE_COLOR_RANGE_FULL;
    api->infoFrame.hdTimings = TRUE;
    head0 = &disp->headState[0];
    head0->pConnectorEvo = connector;
    memset(slot, 0, sizeof(slot));
    lines = warnings = 0;
    refuse = -1;
}

static void Mode(NvU32 vic, NvU32 hdmiVic)
{
    NVT_TIMING timing;

    memset(&timing, 0, sizeof(timing));
    if (vic) {
        check(NvTiming_EnumCEA861bTiming(vic, &timing) == NVT_STATUS_SUCCESS, "the CTA mode is known");
    }
    NvTiming_ConstructVideoInfoframeCtrl(&timing, &api->infoFrame.ctrl);
    memset(&api->infoFrame.vendorSpecificCtrl, 0, sizeof(api->infoFrame.vendorSpecificCtrl));
    if (hdmiVic) {
        api->infoFrame.ctrl.video_format_id = 0; /* as the mode of the EDID's HDMI block comes */
        api->infoFrame.vendorSpecificCtrl.Enable = 1;
        api->infoFrame.vendorSpecificCtrl.VSIFVersion = NVT_VSIF_VERSION_H14B_VSIF;
        api->infoFrame.vendorSpecificCtrl.HDMIFormat = NVT_HDMI_VS_BYTE4_HDMI_VID_FMT_EXT;
        api->infoFrame.vendorSpecificCtrl.HDMI_VIC = hdmiVic;
    }
}

static void Client(const NvU8 *payload, unsigned size)
{
    memset(&head0->hdmiVsifMetadata, 0, sizeof(head0->hdmiVsifMetadata));
    if (payload) {
        memcpy(head0->hdmiVsifMetadata.payload, payload, size);
        head0->hdmiVsifMetadata.payloadSize = size;
    }
}
static void Update(NvBool again)
{
    HadesUpdateDpTunnel(dpy, 0, &api->attributes.color, &api->infoFrame, again);
}

/* the InfoFrame that the common header makes of the same HDMI one */
static int AsTheOthers(const struct Packet *p, const NvU8 *hdmi, NvU32 len)
{
    u8 header[4], data[29];

    memset(data, 0, sizeof(data));
    return drm_dvbridge_pcon_sdp(hdmi, len, header, data, sizeof(data)) == (size_t)(2 + hdmi[2]) && p->on &&
           p->len >= 6u + hdmi[2] && memcmp(p->bytes, header, 4) == 0 && memcmp(p->bytes + 4, data, 2 + hdmi[2]) == 0;
}

static NVHDMIPKT_TYPE Avi(enum Gpu gpu) { return gpu == AD10X ? NVHDMIPKT_TYPE_SHARED_GENERIC3 : NVHDMIPKT_TYPE_SHARED_GENERIC5; }
static NVHDMIPKT_TYPE Vendor(enum Gpu gpu) { return gpu == AD10X ? NVHDMIPKT_TYPE_SHARED_GENERIC4 : NVHDMIPKT_TYPE_SHARED_GENERIC6; }
static int Others(enum Gpu gpu)
{
    int i, n = 0;

    for (i = 0; i <= NVHDMIPKT_INVALID_PKT_TYPE; i++) {
        n += i != (int)Avi(gpu) && i != (int)Vendor(gpu) && slot[i].writes;
    }
    return n;
}

/* ------------------------------------------------------------------------------------------------ what is checked */
static void HdmiVendor(const NvU8 *payload, NvU8 *hdmi)
{
    hdmi[0] = 0x81; hdmi[1] = 1; hdmi[2] = 27; hdmi[3] = 0;
    memcpy(&hdmi[4], payload, 27);
}

/* signal: the vendor InfoFrame of Dolby Vision that the client asks for, Standard or Low-Latency */
static void Tunnel(enum Gpu gpu, const NvU8 *signal)
{
    const NvBool lowLatency = signal[3] == 0x03;
    static const struct { NvU32 vic, hdmiVic, says; const char *name; } modes[] = {
        {16, 0, 16, "1080p60"}, {32, 0, 32, "1080p24"}, {97, 0, 97, "2160p60"}, {93, 3, 93, "2160p24, which HDMI 1.4b names by its HDMI_VIC"},
        {0, 0, 0, "a mode that is none of CTA-861"}};
    NvU8 vendor[31], over[31];
    unsigned i;

    HdmiVendor(signal, vendor);
    HdmiVendor(OVER, over);
    for (i = 0; i < ARRAY_LEN(modes); i++) {
        Plug(gpu);
        where = modes[i].name;
        Mode(modes[i].vic, modes[i].hdmiVic);
        Update(TRUE);
        check(!slot[Avi(gpu)].writes && !slot[Vendor(gpu)].writes && lines == 0, "without Dolby Vision, nothing is written nor said");
        Client(signal, 27);
        Update(TRUE);
        check(AsTheOthers(&slot[Vendor(gpu)], vendor, 31), "the vendor InfoFrame as i915 and amdgpu send it, byte for byte");
        check(slot[Avi(gpu)].on && slot[Avi(gpu)].bytes[1] == 0x82 && slot[Avi(gpu)].bytes[4] == 2 && slot[Avi(gpu)].bytes[5] == 13,
              "and the AVI one, of the version and the size of theirs");
        check(slot[Avi(gpu)].bytes[9] == modes[i].says, "the AVI one names the mode by its CTA VIC");
        if (lowLatency) {
            check((slot[Avi(gpu)].bytes[6] & 0xE0) == 0x20 && (slot[Avi(gpu)].bytes[7] & 0xC0) == 0xC0 &&
                      (slot[Avi(gpu)].bytes[8] & 0x70) == 0x60 && (slot[Avi(gpu)].bytes[8] & 0x0C) == 0x04,
                  "YCbCr 4:2:2 of BT.2020 in limited range: what the converter makes of the RGB that it takes");
        } else {
            check((slot[Avi(gpu)].bytes[6] & 0xE0) == 0 && (slot[Avi(gpu)].bytes[8] & 0x0C) == 0x08, "RGB in full range");
        }
        check((slot[Avi(gpu)].bytes[6] & 0x03) == 2, "underscanned, as with Dolby Vision over HDMI");
        check(Others(gpu) == 0, "no slot of another packet is touched");
        check(dev->hadesAviCtaVic[0][0] == 0 && dev->hadesAviCtaClock[0][0] == 0, "nor is anything kept of the InfoFrames of an HDMI head");
        check(lines == 1 && strstr(lastLine, "through a DisplayPort to HDMI converter") && warnings == 0, "the log says it once");

        /* the AVI InfoFrame of an HDMI head with the same signal */
        connector->type = NVKMS_CONNECTOR_TYPE_HDMI;
        connector->signalFormat = NVKMS_CONNECTOR_SIGNAL_FORMAT_TMDS;
        connector->pDpLibConnector = NULL;
        dpy->hdmiCapable = TRUE;
        memset(&hdmiAvi, 0, sizeof(hdmiAvi));
        {
            NvEvoInfoFrameTransmitControl ctrl;
            struct Packet mine = slot[Avi(gpu)];

            memset(&ctrl, 0, sizeof(ctrl));
            nvUpdateHdmiInfoFrames(disp, 0, &api->attributes.color, &api->infoFrame, &api->infoFrame.flipState, &ctrl, dpy);
            check(hdmiAvi.on && hdmiAvi.bytes[2] == 15, "NVKMS makes the one of an HDMI head of 15 bytes");
            hdmiAvi.bytes[1] = 2; /* without the last two, of the frame rate, it is of version 2 */
            hdmiAvi.bytes[2] = 13;
            check(AsTheOthers(&mine, hdmiAvi.bytes, 17), "the AVI InfoFrame is the one that an HDMI head sends");
        }
    }

    where = lowLatency ? "from one to another, Low-Latency" : "from one to another";
    Plug(gpu);
    Mode(97, 0);
    Client(signal, 27);
    Update(TRUE);
    Update(FALSE);
    check(slot[Avi(gpu)].writes == 1 && slot[Vendor(gpu)].writes == 1, "a flip that changes nothing of it writes nothing");
    Update(TRUE);
    check(slot[Avi(gpu)].writes == 2 && slot[Vendor(gpu)].writes == 2 && lines == 1, "every InfoFrame again: written, and not said again");
    Client(NULL, 0);
    Update(TRUE);
    check(!slot[Avi(gpu)].on && AsTheOthers(&slot[Vendor(gpu)], over, 31), "its end is said, and the AVI one is the converter's again");
    check(lines == 2 && strstr(lastLine, "ended"), "and the log says so");
    Update(TRUE); Update(FALSE);
    check(!slot[Avi(gpu)].on && AsTheOthers(&slot[Vendor(gpu)], over, 31) && lines == 2, "it goes on, and is not said again");
    Client(signal, 27);
    Update(TRUE);
    check(slot[Avi(gpu)].on && AsTheOthers(&slot[Vendor(gpu)], vendor, 31) && lines == 3, "the next video starts as the first");
    Client(HDR10PLUS, 27);
    Update(FALSE);
    check(!slot[Avi(gpu)].on && !slot[Vendor(gpu)].on, "another vendor InfoFrame: neither stays");
    Client(NULL, 0);
    Update(TRUE);
    check(!slot[Vendor(gpu)].on, "and no end is said after it");
    Client(STANDARD, 27);
    Update(TRUE);
    memset(&dpy->hadesDpConverter, 0, sizeof(dpy->hadesDpConverter));
    Update(TRUE);
    check(!slot[Avi(gpu)].on && !slot[Vendor(gpu)].on, "a converter that is gone: neither stays");
    dpy->hadesDpConverter = BRANCH;
    Update(TRUE);
    HadesDpTunnelOver(disp, 0);
    check(!slot[Avi(gpu)].on && !slot[Vendor(gpu)].on, "a head that goes to an HDMI display: neither stays");
    slot[Avi(gpu)].on = slot[Vendor(gpu)].on = 1;
    HadesDpTunnelOver(disp, 0);
    check(slot[Avi(gpu)].on && slot[Vendor(gpu)].on, "and one that never had them leaves those slots alone");

    where = "a packet that cannot be written";
    for (i = 0; i < 2; i++) {
        Plug(gpu);
        Mode(97, 0);
        Client(STANDARD, 27);
        refuse = i ? Vendor(gpu) : Avi(gpu);
        Update(TRUE);
        check(!slot[Avi(gpu)].on && !slot[Vendor(gpu)].on && warnings == 1, "none of the two goes out, and the log says it");
        refuse = -1;
        Update(TRUE);
        check(slot[Avi(gpu)].on && slot[Vendor(gpu)].on, "the next update tries again");
    }
    where = "without the EDID";
    Plug(gpu);
    Client(STANDARD, 27);
    dpy->parsedEdid.valid = FALSE;
    Update(TRUE);
    check(!slot[Avi(gpu)].writes && !slot[Vendor(gpu)].writes, "nothing goes out");
}

/* what the flip or the mode set that carries it is asked for */
static NvBool Asked(const NVHwModeTimingsEvo *timings, const NVFlipEvoHwState *flip, const NVDscInfoEvoRec *dsc)
{
    return HadesDpTunnelAllowed(dev, 0, timings, flip, connector, &api->attributes.color, dsc);
}
static void Validation(void)
{
    NVHwModeTimingsEvo timings;
    NVFlipEvoHwState *flip = calloc(1, sizeof(*flip));
    NVDscInfoEvoRec dsc;
    int i;

    memset(&timings, 0, sizeof(timings));
    memset(&dsc, 0, sizeof(dsc));
    dsc.type = NV_DSC_INFO_EVO_TYPE_DISABLED;
    timings.vrr.type = NVKMS_VRR_TYPE_NONE;
    timings.yuv420Mode = NV_YUV420_MODE_NONE;
    where = "a request";
#define STANDARD_AGAIN() do { Plug(AD10X); memcpy(flip->hdmiVsifMetadata.payload, STANDARD, 27); \
        flip->hdmiVsifMetadata.payloadSize = 27; flip->dirty.hdmiVsifMetadata = TRUE; } while (0)
    STANDARD_AGAIN();
    check(Asked(&timings, flip, &dsc) && lines == 0, "RGB at 8 bpc in full range, without DSC, VRR, 3D nor HDR: it passes");
    memcpy(flip->hdmiVsifMetadata.payload, LOW_LATENCY, 27);
    check(Asked(&timings, flip, &dsc) && lines == 0, "and Low-Latency with the same: its picture is RGB there");
    timings.vrr.type = NVKMS_VRR_TYPE_GAMING;
    check(!Asked(&timings, flip, &dsc) && strstr(lastLine, "VRR"), "but not with VRR either");
    timings.vrr.type = NVKMS_VRR_TYPE_NONE;
    memcpy(flip->hdmiVsifMetadata.payload, OVER, 27);
    check(!Asked(&timings, flip, &dsc) && strstr(lastLine, "Low-Latency"), "the InfoFrame of its end is not a client's to send");
    STANDARD_AGAIN();
    memset(flip->hdmiVsifMetadata.payload, 0, sizeof(flip->hdmiVsifMetadata.payload));
    memcpy(flip->hdmiVsifMetadata.payload, HDMI14B, 24);
    flip->hdmiVsifMetadata.payloadSize = 24;
    check(!Asked(&timings, flip, &dsc) && strstr(lastLine, "Standard and Low-Latency"), "the signal of HDMI 1.4b is refused");
    STANDARD_AGAIN();
    memset(&dpy->hadesDpConverter, 0, sizeof(dpy->hadesDpConverter));
    check(!Asked(&timings, flip, &dsc) && strstr(lastLine, "no DisplayPort to HDMI converter"), "a DisplayPort display is refused");
    flip->dirty.hdmiVsifMetadata = FALSE;
    check(Asked(&timings, flip, &dsc), "but not a flip that changes nothing of it, to a display that is gone");
    flip->dirty.hdmiVsifMetadata = TRUE;
    check(!Asked(&timings, flip, &dsc) && !Asked(&timings, flip, &dsc) && lines == 1, "a refusal is said once in a row");
    STANDARD_AGAIN();
    dpy->hadesDpConverter.control[2] = 0x02;
    check(!Asked(&timings, flip, &dsc) && strstr(lastLine, "convert"), "a converter that converts to 4:2:2 is refused");
    for (i = 0; i < 3; i++) {
        STANDARD_AGAIN();
        if (i == 0) {
            api->attributes.color.format = NV_KMS_DPY_ATTRIBUTE_CURRENT_COLOR_FORMAT_YCbCr444;
        } else if (i == 1) {
            api->attributes.color.bpc = NV_KMS_DPY_ATTRIBUTE_CURRENT_COLOR_BPC_10;
        } else {
            api->attributes.color.range = NV_KMS_DPY_ATTRIBUTE_COLOR_RANGE_LIMITED;
        }
        check(!Asked(&timings, flip, &dsc) && strstr(lastLine, "RGB at 8 bpc"), "YCbCr, 10 bpc and limited range are refused");
    }
    STANDARD_AGAIN();
    timings.yuv420Mode = NV_YUV420_MODE_HW;
    check(!Asked(&timings, flip, &dsc), "YCbCr 4:2:0 is refused");
    timings.yuv420Mode = NV_YUV420_MODE_NONE;
    dsc.type = NV_DSC_INFO_EVO_TYPE_DP;
    check(!Asked(&timings, flip, &dsc) && strstr(lastLine, "DSC"), "a compressed stream is refused");
    dsc.type = NV_DSC_INFO_EVO_TYPE_DISABLED;
    timings.vrr.type = NVKMS_VRR_TYPE_GAMING;
    check(!Asked(&timings, flip, &dsc) && strstr(lastLine, "VRR"), "VRR is refused");
    timings.vrr.type = NVKMS_VRR_TYPE_NONE;
    timings.hdmi3D = TRUE;
    check(!Asked(&timings, flip, &dsc) && strstr(lastLine, "3D"), "a 3D mode is refused");
    timings.hdmi3D = FALSE;
    flip->hdrInfoFrame.enabled = TRUE;
    check(!Asked(&timings, flip, &dsc) && strstr(lastLine, "HDR"), "HDR metadata of the head is refused with it");
    flip->dirty.hdmiVsifMetadata = FALSE;
    check(!Asked(&timings, flip, &dsc), "HDR metadata that comes to a head that has it too");
    flip->hdrInfoFrame.enabled = FALSE;
    flip->dirty.hdmiVsifMetadata = TRUE;
    flip->layer[1].hdrStaticMetadata.enabled = TRUE;
    check(!Asked(&timings, flip, &dsc), "and that of a layer");
    flip->layer[1].hdrStaticMetadata.enabled = FALSE;
    check(Asked(&timings, flip, &dsc), "without any of them it passes again");
    check(!Asked(NULL, flip, &dsc) && !Asked(&timings, flip, NULL), "a head that says nothing of its mode is refused");
    free(flip);
}

/* the way to the display and the registers, against the common header, in every case of what they look at */
static void Route(void)
{
    static const NvU8 revs[] = {0x00, 0x10, 0x11, 0x12, 0x13, 0x14, 0x20};
    unsigned rev, type, branch, uhbr, hdmi, dolby, flags, i, wrong = 0, converts = 0, n = 0;
    struct NvHadesDpConverter c, d;

    where = "the way to the display";
    for (rev = 0; rev < ARRAY_LEN(revs); rev++) for (type = 0; type < 8; type++) for (branch = 0; branch < 2; branch++)
    for (uhbr = 0; uhbr < 2; uhbr++) for (hdmi = 0; hdmi < 2; hdmi++) for (dolby = 0; dolby < 2; dolby++)
    for (flags = 0; flags < 16; flags++) {
        const NvBool ready = (flags & 0x01) && (flags & 0x04) && (flags & 0x08);
        NvU32 want, got;

        memset(&c, 0, sizeof(c));
        c.caps[0] = revs[rev];
        c.caps[5] = 0x10 | branch;
        c.caps[6] = 0x01 | (uhbr << 1);
        c.ports[0] = 0x08 | type;
        c.flags = flags;
        got = nvHadesDpConverterRoute(&c, hdmi, dolby);
        want = drm_dvbridge_pcon_route(branch, revs[rev] >= 0x11 && type == 3, hdmi, false, uhbr, dolby);
        want = !ready ? NV_HADES_DP_CONVERTER_NONE :
               want == DRM_DVBRIDGE_PCON_WHERE_BRANCH ? NV_HADES_DP_CONVERTER_BRANCH :
               want == DRM_DVBRIDGE_PCON_WHERE_HIDDEN ? NV_HADES_DP_CONVERTER_HIDDEN : NV_HADES_DP_CONVERTER_NONE;
        wrong += got != want;
        n++;
    }
    check(wrong == 0 && n == 14336, "the one of i915 and amdgpu in every case, and none where it was not read");
    c = BRANCH;
    check(!nvHadesDpConverterConverts(&c), "a converter as it starts converts nothing");
    for (i = 0; i < 8; i++) {
        c = BRANCH; c.control[0] = 1 << i;
        converts |= nvHadesDpConverterConverts(&c) << i;
        c = BRANCH; c.control[1] = 1 << i;
        converts |= nvHadesDpConverterConverts(&c) << (8 + i);
        c = BRANCH; c.control[2] = 1 << i;
        converts |= nvHadesDpConverterConverts(&c) << (16 + i);
    }
    check(converts == 0x730100, "4:2:0, 4:2:2, its DSC encoder and RGB to YCbCr convert the picture; the other bits do not");
    c = BRANCH; c.flags &= ~NV_HADES_DP_CONVERTER_CONTROL_READ;
    check(nvHadesDpConverterConverts(&c), "registers that could not be read count as set");
    c.caps[0] = 0x12;
    check(!nvHadesDpConverterConverts(&c), "a DPCD before 1.3 has none");
    c = BRANCH; c.caps[5] = 0; c.control[2] = 0x02; c.flags &= ~NV_HADES_DP_CONVERTER_CONTROL_READ;
    check(!nvHadesDpConverterConverts(&c), "nor a display that is no branch device");

    where = "the values of the attribute";
    for (i = 0; i < sizeof(c); i++) {
        ((NvU8 *)&c)[i] = (NvU8)(0xA1 + i * 5);
    }
    memset(&d, 0, sizeof(d));
    Plug(AD10X);
    dpy->hadesDpConverter = c;
    dpy->hadesDpConverter.flags &= ~NV_HADES_DP_CONVERTER_PACKETS;
    c.flags |= NV_HADES_DP_CONVERTER_PACKETS;
    for (i = 0; i < NV_HADES_DP_CONVERTER_WORDS; i++) {
        NvS64 v = 0;

        check(GetHadesDpConverter(dpy, i, &v), "it answers");
        nvHadesDpConverterSetWord(&d, i, (NvU64)v);
    }
    check(memcmp(&c, &d, sizeof(c)) == 0, "the 48 bytes come back as they were, with the slots of the connector");
    check(nvHadesDpConverterWord(&c, NV_HADES_DP_CONVERTER_WORDS) == 0, "and there is no other value");

    where = "the connectors";
    for (i = 0; i < 3; i++) {
        Plug(i);
        check(nvHadesConnectorDpTunnelPackets(connector) == (i != TURING), "RTX 40 and 50 have the slots, the ones before them none");
        connector->type = NVKMS_CONNECTOR_TYPE_USBC;
        check(nvHadesConnectorDpTunnelPackets(connector) == (i != TURING), "on a USB-C port too");
        connector->type = NVKMS_CONNECTOR_TYPE_DP_SERIALIZER;
        check(!nvHadesConnectorDpTunnelPackets(connector), "not on another output");
        connector->type = NVKMS_CONNECTOR_TYPE_DP;
        connector->pDpLibConnector = NULL;
        check(!nvHadesConnectorDpTunnelPackets(connector), "nor on the TMDS output of the port");
        check(nvHadesDpyConverterRoute(dpy) == NV_HADES_DP_CONVERTER_NONE, "where no converter counts");
        dpy->hadesDpConverter.flags &= ~NV_HADES_DP_CONVERTER_PACKETS;
        {
            NvS64 v = 0;

            GetHadesDpConverter(dpy, 1, &v);
            check(((v >> 56) & NV_HADES_DP_CONVERTER_PACKETS) == 0, "and the attribute says so");
        }
    }
    Plug(AD10X);
    check(nvHadesDpyConverterRoute(dpy) == NV_HADES_DP_CONVERTER_BRANCH, "a converter that declares itself");
    dpy->hadesDpConverter.caps[5] = 0;
    check(nvHadesDpyConverterRoute(dpy) == NV_HADES_DP_CONVERTER_HIDDEN, "one that answers as the display");
    dpy->parsedEdid.info.ext861.valid.dv_static_metadata = 0;
    check(nvHadesDpyConverterRoute(dpy) == NV_HADES_DP_CONVERTER_NONE, "a DisplayPort display with an HDMI EDID and without Dolby Vision");
    dpy->parsedEdid.info.ext861_2.valid.dv_static_metadata = 1;
    check(nvHadesDpyConverterRoute(dpy) == NV_HADES_DP_CONVERTER_HIDDEN, "the Dolby block in the second CTA extension");
    dpy->parsedEdid.info.ext861.vsdb[0].ieee_id = 0x123456;
    check(nvHadesDpyConverterRoute(dpy) == NV_HADES_DP_CONVERTER_NONE, "an EDID that is not of an HDMI display");
}

/* the InfoFrame SDP, and the HDR10+ one, which was made on its own before */
static void Sdp(void)
{
    NvU8 packet[NV_HADES_HDR10PLUS_DP_SLOT_SIZE], want[NV_HADES_HDR10PLUS_DP_SLOT_SIZE], payload[40];
    unsigned i;

    where = "the AVI InfoFrame for a converter";
    {
        NvU8 avi[15] = {0x02, 0x20, 0x08, 97}, version = 4;

        check(nvHadesAviForConverter(avi, 15, &version) == 13 && version == 2, "13 bytes of version 2");
        avi[3] = 199;
        check(nvHadesAviForConverter(avi, 15, &version) == 13 && version == 3, "of version 3 where the VIC needs its eighth bit");
        avi[1] = 0xE0; avi[2] = 0x60;
        check(nvHadesAviForConverter(avi, 15, &version) == 13 && version == 3, "BT.2020 needs no more");
        avi[2] = 0x70;
        check(nvHadesAviForConverter(avi, 15, &version) == 14 && version == 4, "a colorimetry of the 14th byte keeps it");
    }

    where = "the InfoFrame SDP";
    for (i = 0; i < sizeof(payload); i++) {
        payload[i] = (NvU8)(3 + 7 * i);
    }
    memset(want, 0, sizeof(want));
    want[1] = 0x81; want[2] = 0x1D; want[3] = 0x4C; want[4] = 1; want[5] = 27;
    memcpy(&want[6], payload, 27);
    memset(packet, 0xEE, sizeof(packet));
    check(nvHadesHdr10PlusDpSdp(payload, packet) == 33 && memcmp(packet, want, sizeof(want)) == 0, "the one of HDR10+, byte for byte as before");
    memset(packet, 0xEE, sizeof(packet));
    want[1] = 0x82; want[4] = 2; want[5] = 13;
    memset(&want[6 + 13], 0, 14);
    check(nvHadesInfoFrameDpSdp(0x82, 2, payload, 13, packet) == 33 && memcmp(packet, want, sizeof(want)) == 0, "one of 13 bytes, and zeros after it");
    memset(packet, 0xEE, sizeof(packet));
    memset(want, 0, sizeof(want));
    check(nvHadesInfoFrameDpSdp(0x81, 1, payload, 28, packet) == 0 && memcmp(packet, want, sizeof(want)) == 0, "a payload that does not fit is not sent");
}

int main(void)
{
    Tunnel(AD10X, STANDARD);
    Tunnel(AD10X, LOW_LATENCY);
    Tunnel(BLACKWELL, STANDARD);
    Tunnel(BLACKWELL, LOW_LATENCY);
    Validation();
    Route();
    Sdp();
    printf("%u checks, %u failed\n", checks, failed);
    return failed ? 1 : 0;
}
