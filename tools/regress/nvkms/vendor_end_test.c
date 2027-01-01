/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The end of Dolby Vision and of 3D, said to the display (run-nvkms.sh, stage vendorend): nvUpdateHdmiInfoFrames() of
 * the tree, all of nvkms-hdmi.c as it is, on heads that go from one signal to another. In place of the GPU, the slots
 * of its InfoFrames, as each HAL has them; in place of the display, one that does not read a silence: it stays in Dolby
 * Vision or in 3D until an InfoFrame of every frame tells it something else.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nvkms-hdmi.c"

/* the header of nvidia-legacy-open names the size of the HDMI 1.4b payload its own way */
#ifdef NVKMS_HADES_DV_HDMI14B_PAYLOAD_SIZE
#define LEGACY 1
#else
#define LEGACY 0
#endif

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

/* ------------------------------------------------------------------------------------------------ the GPU */
struct Slot {
    int on;    /* sent with every frame */
    int len;   /* of the payload, from the IEEE OUI on (the vendor one) */
    int type;
    NvU8 payload[32];
};
static struct Slot vendorSlot, hdrSlot, genericSlot;
static int shared; /* the HDR InfoFrame goes in the vendor-specific slot */
static int logged; /* the lines of the end */
static int linesOff;

enum Tv { TV_SDR, TV_HDR, TV_DOLBY, TV_3D };
static enum Tv tv;

static void Reads(const struct Slot *s)
{
    const NvU8 *p = s->payload;

    if (!s->on) {
        return; /* it does not read a silence */
    }
    if (s->type == NVT_INFOFRAME_TYPE_DYNAMIC_RANGE_MASTERING) {
        /* the one of HDR; that of SDR says nothing of Dolby Vision nor of 3D */
        if (p[0] == 2) {
            tv = TV_HDR;
        } else if (tv == TV_HDR) {
            tv = TV_SDR;
        }
        return;
    }
    if (p[0] == 0x46 && p[1] == 0xD0 && p[2] == 0x00) {
        if (p[3] & 2) {
            tv = TV_DOLBY;
        } else if (tv == TV_DOLBY) {
            tv = TV_SDR;
        }
    } else if (p[0] == 0x03 && p[1] == 0x0C && p[2] == 0x00) {
        if (s->len == 24) {
            tv = TV_DOLBY;
        } else if ((p[3] >> 5) == 2) {
            tv = TV_3D;
        } else if (tv == TV_DOLBY || tv == TV_3D) {
            tv = TV_SDR;
        }
    } else if (tv == TV_DOLBY || tv == TV_3D) {
        tv = TV_SDR; /* another vendor InfoFrame in its place */
    }
}

static void Put(const NVT_INFOFRAME_HEADER *pHeader, NvU32 size, int everyFrame)
{
    struct Slot *s = (pHeader->type == NVT_INFOFRAME_TYPE_DYNAMIC_RANGE_MASTERING && !shared) ? &hdrSlot : &vendorSlot;

    if (pHeader->type != NVT_INFOFRAME_TYPE_VENDOR_SPECIFIC &&
        pHeader->type != NVT_INFOFRAME_TYPE_DYNAMIC_RANGE_MASTERING) {
        return; /* the AVI one */
    }
    check(size == sizeof(*pHeader) + pHeader->length, "the size of an InfoFrame is that of its header and payload");
    memset(s, 0, sizeof(*s));
    s->on = everyFrame;
    s->type = pHeader->type;
    s->len = pHeader->length;
    memcpy(s->payload, (const NvU8 *)pHeader + sizeof(*pHeader), pHeader->length > 32 ? 32 : pHeader->length);
}

static void Off(NvU8 type)
{
    if (type == NVT_INFOFRAME_TYPE_VENDOR_SPECIFIC) {
        memset(&vendorSlot, 0, sizeof(vendorSlot));
    }
}

#if LEGACY
void nvEvo1SendHdmiInfoFrame(const NVDispEvoRec *pDispEvo, const NvU32 head, const NvEvoInfoFrameTransmitControl ctrl,
                             const NVT_INFOFRAME_HEADER *pHeader, const NvU32 size, NvBool needChecksum)
{
    check(needChecksum, "the GPU makes the checksum");
    Put(pHeader, size, ctrl == NV_EVO_INFOFRAME_TRANSMIT_CONTROL_EVERY_FRAME);
}
static void SendCA(const NVDispEvoRec *pDispEvo, const NvU32 head, const NvEvoInfoFrameTransmitControl ctrl,
                   const NVT_INFOFRAME_HEADER *pHeader, const NvU32 size, NvBool needChecksum)
{
    nvEvo1SendHdmiInfoFrame(pDispEvo, head, ctrl, pHeader, size, needChecksum);
}
static void Disable(const NVDispEvoRec *pDispEvo, const NvU32 head, const NvU8 type)
{
    Off(type);
}
void nvHadesEvo1DisableHdmiGenericInfoFrame(const NVDispEvoRec *pDispEvo, const NvU32 head)
{
    memset(&genericSlot, 0, sizeof(genericSlot));
}
int nvkms_memcmp(const void *a, const void *b, size_t n) { return memcmp(a, b, n); }
#else
static void Send(const NVDispEvoRec *pDispEvo, const NvU32 head, const NvEvoInfoFrameTransmitControl *ctrl,
                 const NVT_INFOFRAME_HEADER *pHeader, const NvU32 size, NvBool needChecksum)
{
    check(needChecksum, "the GPU makes the checksum");
    Put(pHeader, size, ctrl->frequency == NV_EVO_INFOFRAME_TRANSMIT_FREQUENCY_EVERY_FRAME);
}
static void Disable(const NVDispEvoRec *pDispEvo, const NvU32 head, const NvEvoInfoFrameTransmitControl *ctrl,
                    const NvU8 type)
{
    Off(type);
}
NvBool nvDpyIsHDRCapable(const NVDpyEvoRec *pDpyEvo) { return TRUE; }
void nvHadesLogHdmiPacket(const NVDispEvoRec *pDispEvo, const NvU32 head, const NvU32 slot, const NvU32 name,
                          const NvU8 *pPacket, const NvU32 packetLen, const NvU32 pb1) { }
NVHDMIPKT_RESULT NvHdmiPkt_PacketCtrl(NvHdmiPkt_Handle h, NvU32 sd, NvU32 id, NvU32 head, NVHDMIPKT_TYPE type,
                                      NVHDMIPKT_TC tc)
{
    memset(&genericSlot, 0, sizeof(genericSlot));
    return NVHDMIPKT_SUCCESS;
}
/* HDR10+ next to it, and the HDMI_VIC of the mode next to a Dolby one: they go in slots of their own */
NVHDMIPKT_RESULT NvHdmiPkt_SetupAdvancedInfoframe(NvHdmiPkt_Handle h, NvU32 sd, NvU32 head, NVHDMIPKT_TYPE type,
                                                  ADVANCED_INFOFRAME const *p)
{
    return NVHDMIPKT_SUCCESS;
}
#endif
NVHDMIPKT_RESULT NvHdmiPkt_PacketWrite(NvHdmiPkt_Handle h, NvU32 sd, NvU32 id, NvU32 head, NVHDMIPKT_TYPE type,
                                       NVHDMIPKT_TC tc, NvU32 len, NvU8 const *const p)
{
    return NVHDMIPKT_SUCCESS;
}

void nvHadesEvo1SendHdmiGenericInfoFrame(const NVDispEvoRec *pDispEvo, const NvU32 head,
                                         const NVT_INFOFRAME_HEADER *pHeader, const NvU32 size)
{
    memset(&genericSlot, 0, sizeof(genericSlot));
    genericSlot.on = 1;
    genericSlot.type = NVT_INFOFRAME_TYPE_VENDOR_SPECIFIC;
    genericSlot.len = pHeader->length;
    memcpy(genericSlot.payload, (const NvU8 *)pHeader + sizeof(*pHeader), pHeader->length > 32 ? 32 : pHeader->length);
}
void nvDpyAssignSDRInfoFramePayload(NVT_HDR_INFOFRAME_PAYLOAD *p) { memset(p, 0, sizeof(*p)); }
void nvEvoLogDisp(const NVDispEvoRec *pDispEvo, NVEvoLogType type, const char *fmt, ...)
{
    if (strstr(fmt, "tells the display that")) {
        logged++;
    } else if (strstr(fmt, "could not")) {
        linesOff++;
    }
}
void *nvkms_memcpy(void *d, const void *s, size_t n) { return memcpy(d, s, n); }
void *nvkms_memset(void *d, NvU8 c, size_t n) { return memset(d, c, n); }
NvBool nvkms_hades_avi_underscan(void) { return FALSE; }

/* ------------------------------------------------------------------------------------------------ a head */
static NVDevEvoRec *dev;
static NVDispEvoRec *disp;
static NVDpyEvoRec *dpy;
static NVConnectorEvoRec *connector;
static NVDispApiHeadStateEvoRec *api;
static NVDispHeadStateEvoRec *head0;

static const NvU8 STANDARD[27] = {0x46, 0xD0, 0x00, 0x02};
static const NvU8 LOW_LATENCY[27] = {0x46, 0xD0, 0x00, 0x03};
static const NvU8 HDMI14B[24] = {0x03, 0x0C, 0x00};
static const NvU8 SIDE_BY_SIDE[6] = {0x03, 0x0C, 0x00, 0x40, 0x80, 0x00};
static const NvU8 TOP_BOTTOM[5] = {0x03, 0x0C, 0x00, 0x40, 0x60};
static const NvU8 HDR10PLUS[27] = {0x8B, 0x84, 0x90, 0x40};
static const NvU8 OTHER[8] = {0x11, 0x22, 0x33, 0x02};

static const NvU8 DOLBY_OVER[27] = {0x46, 0xD0, 0x00, 0x00};
static const NvU8 NO_FORMAT[4] = {0x03, 0x0C, 0x00, 0x00};

/* the HALs of the two drivers, of which only these two calls matter here */
#if LEGACY
static NVEvoHAL hal1 = {.SendHdmiInfoFrame = nvEvo1SendHdmiInfoFrame, .DisableHdmiInfoFrame = Disable};
static NVEvoHAL halCA = {.SendHdmiInfoFrame = SendCA, .DisableHdmiInfoFrame = Disable};
#else
static NVEvoHAL hal = {.SendHdmiInfoFrame = Send, .DisableHdmiInfoFrame = Disable};
#endif

/* kind: 0 the slots apart (RTX 50; Volta in the older driver), 1 one slot (Turing, Ampere; Maxwell, Pascal), 2 one slot
   and the shared generic ones (Ada) */
static void Plug(int kind)
{
    free(dev); free(disp); free(dpy); free(connector);
    dev = calloc(1, sizeof(*dev)); disp = calloc(1, sizeof(*disp));
    dpy = calloc(1, sizeof(*dpy)); connector = calloc(1, sizeof(*connector));
    shared = kind != 0;
#if LEGACY
    dev->hal = shared ? &hal1 : &halCA;
#else
    dev->hal = &hal;
    dev->caps.supportsGenericSharedInfoFrames = kind == 0;
    dev->dispClass = kind == 2 ? NVC770_DISPLAY : 0;
#endif
    disp->pDevEvo = dev;
    connector->pDispEvo = disp;
    connector->type = NVKMS_CONNECTOR_TYPE_HDMI;
    connector->signalFormat = NVKMS_CONNECTOR_SIGNAL_FORMAT_TMDS;
    connector->legacyType = NV0073_CTRL_SPECIFIC_OR_TYPE_SOR;
    dpy->pDispEvo = disp;
    dpy->pConnectorEvo = connector;
    dpy->hdmiCapable = TRUE;
    dpy->apiHead = 0;
    dpy->parsedEdid.valid = TRUE;
    dpy->parsedEdid.info.hdr_static_metadata_info.supported_eotf.smpte_st_2084_eotf = 1;
    dpy->parsedEdid.info.hdr_static_metadata_info.static_metadata_type = 1;
    dpy->parsedEdid.info.HDMI3DSupported = 1;
    dpy->parsedEdid.info.ext861.revision = NVT_CEA861_REV_F; /* and its HDMI block, or it is no HDMI display */
    dpy->parsedEdid.info.ext861.total_vsdb = 1;
    dpy->parsedEdid.info.ext861.vsdb[0].ieee_id = NVT_CEA861_HDMI_IEEE_ID;
    dpy->parsedEdid.info.hdmiForumInfo.uhd_vic = 1;
    api = &disp->apiHeadState[0];
    head0 = &disp->headState[0];
    head0->pConnectorEvo = connector;
    head0->hdrInfoFrame.state = NVKMS_HDR_INFOFRAME_STATE_DISABLED;
    memset(&vendorSlot, 0, sizeof(vendorSlot));
    memset(&hdrSlot, 0, sizeof(hdrSlot));
    memset(&genericSlot, 0, sizeof(genericSlot));
    logged = 0;
    tv = TV_SDR;
}

/* the client's vendor InfoFrame from now on (NULL: none) */
static void Client(const NvU8 *payload, unsigned size)
{
#if LEGACY
    struct NvKmsHdmiVsifMetadata *p = &api->infoFrame.hdmiVsifMetadata, *plus = &api->infoFrame.hdr10PlusVsif;

    memset(plus, 0, sizeof(*plus));
    if (payload == HDR10PLUS) { /* the older driver keeps it apart */
        memset(p, 0, sizeof(*p));
        p = plus;
    }
#else
    struct NvKmsHdmiVsifMetadata *p = &head0->hdmiVsifMetadata;
#endif
    memset(p, 0, sizeof(*p));
    if (payload) {
        memcpy(p->payload, payload, size);
        p->payloadSize = size;
    }
}

enum { SDR_NOW = NVKMS_HDR_INFOFRAME_STATE_DISABLED, HDR_NOW = NVKMS_HDR_INFOFRAME_STATE_ENABLED,
       HDR_OVER = NVKMS_HDR_INFOFRAME_STATE_TRANSITIONING };

static void Hdr(int state)
{
    head0->hdrInfoFrame.state = state;
    head0->hdrInfoFrame.eotf = 2;
}

/* NVKMS's own vendor InfoFrame: none (0), the HDMI_VIC of a 4K mode, or frame packing */
static void Own(int format, int vic)
{
    NVT_VENDOR_SPECIFIC_INFOFRAME_CTRL *p = &api->infoFrame.vendorSpecificCtrl;

    memset(p, 0, sizeof(*p));
    p->Enable = format != 0;
    p->VSIFVersion = NVT_VSIF_VERSION_H14B_VSIF;
    p->HDMIFormat = format;
    p->HDMI_VIC = vic;
}

static void Update(void)
{
#if LEGACY
    nvUpdateHdmiInfoFrames(disp, 0, &api->attributes.color, &api->infoFrame, dpy);
#else
    NvEvoInfoFrameTransmitControl ctrl;

    memset(&ctrl, 0, sizeof(ctrl));
    nvUpdateHdmiInfoFrames(disp, 0, &api->attributes.color, &api->infoFrame, &api->infoFrame.flipState, &ctrl, dpy);
#endif
    Reads(&hdrSlot);
    Reads(&genericSlot);
    Reads(&vendorSlot);
}

static int Is(const struct Slot *s, const NvU8 *payload, int len)
{
    return s->on && s->type == NVT_INFOFRAME_TYPE_VENDOR_SPECIFIC && s->len == len &&
           memcmp(s->payload, payload, len) == 0;
}
static int HdrGoes(void)
{
    const struct Slot *s = shared ? &vendorSlot : &hdrSlot;

    return s->on && s->type == NVT_INFOFRAME_TYPE_DYNAMIC_RANGE_MASTERING && s->payload[0] == 2;
}
/* nothing of an end in any slot */
static int Silent(void)
{
    return !Is(&vendorSlot, DOLBY_OVER, 27) && !Is(&vendorSlot, NO_FORMAT, 4) && !Is(&genericSlot, DOLBY_OVER, 27) &&
           !Is(&genericSlot, NO_FORMAT, 4);
}

/* ------------------------------------------------------------------------------------------------ what is checked */
static void Never(int kind)
{
    /* a display that was sent neither Dolby Vision nor 3D gets what it got */
    Plug(kind);
    Update();
    check(Silent() && !vendorSlot.on, "SDR: no vendor InfoFrame");
    Hdr(HDR_NOW); Update();
    check(HdrGoes() && Silent(), "HDR10: its InfoFrame, and no vendor one");
    Client(HDR10PLUS, 27); Update();
    check(HdrGoes() && Silent(), "HDR10+: the HDR InfoFrame next to it, and no end");
    Client(NULL, 0); Update(); Hdr(HDR_OVER); Update(); Hdr(SDR_NOW); Update();
    check(Silent() && tv == TV_SDR, "after HDR10+: no end of anything");
    Own(NVT_HDMI_VS_BYTE4_HDMI_VID_FMT_EXT, 3); dpy->parsedEdid.info.hdmiForumInfo.uhd_vic = 0; Update();
    check(shared ? !vendorSlot.on : vendorSlot.on && vendorSlot.payload[4] == 3,
          "a 4K mode: what NVKMS sends, its HDMI_VIC, or one SDR InfoFrame over it");
    check(Silent(), "a 4K mode: no end of anything");
    Own(0, 0); Update();
    check(Silent() && !vendorSlot.on, "after it: nothing");
    Client(OTHER, 8); Update();
    check(Is(&vendorSlot, OTHER, 8), "another client's vendor InfoFrame, as it is");
    Client(NULL, 0); Update();
    check(Silent() && !vendorSlot.on, "after it: nothing");
    Client(DOLBY_OVER, 27); Update(); Client(NULL, 0); Update();
    check(Silent() && !vendorSlot.on, "a client that says the end itself: nothing after it");
    check(logged == 0, "and the log says nothing of an end");
}

static void Ends(int kind, const char *name, const NvU8 *payload, int size, const NvU8 *over, int overSize, enum Tv in)
{
    char text[160];
    int i;

    Plug(kind);
    Update();
    Client(payload, size); Update();
    snprintf(text, sizeof(text), "%s: it goes out as the client gives it", name);
    check(Is(&vendorSlot, payload, size) && tv == in, text);
    Update();
    check(Is(&vendorSlot, payload, size) && logged == 0, "a later change leaves it");
    Client(NULL, 0); Update();
    snprintf(text, sizeof(text), "%s ended: said, in every frame", name);
    check(Is(&vendorSlot, over, overSize) && tv == TV_SDR, text);
    check(logged == 1, "the log says it once");
    for (i = 0; i < 3; i++) {
        Update(); /* the mode of the menus, the kernel console */
    }
    check(Is(&vendorSlot, over, overSize) && logged == 1, "it goes on, and the log does not repeat it");

    /* HDR10 after it */
    Hdr(HDR_NOW); Update();
    check(HdrGoes() && tv == TV_HDR, "HDR10 after it: its InfoFrame");
    check(shared ? Silent() : Is(&vendorSlot, over, overSize), "HDR10 after it: the end only next to it, in its own slot");
    Hdr(HDR_OVER); Update();
    check(tv == TV_SDR, "HDR10 over: the display is told so for two seconds");
    Hdr(SDR_NOW); Update();
    check(Is(&vendorSlot, over, overSize), "and the end again where the slot was taken");

    /* the same video again */
    Client(payload, size); Update();
    check(Is(&vendorSlot, payload, size) && tv == in, "again: it starts as the first time");
    logged = 0;
    Client(NULL, 0); Update();
    check(Is(&vendorSlot, over, overSize) && tv == TV_SDR && logged == 1, "again: its end is said again");

    /* another vendor InfoFrame takes its place, for good */
    Own(NVT_HDMI_VS_BYTE4_HDMI_VID_FMT_EXT, 1); dpy->parsedEdid.info.hdmiForumInfo.uhd_vic = 0; Update();
    check(vendorSlot.on && vendorSlot.payload[3] == 0x20 && vendorSlot.payload[4] == 1, "a 4K mode's HDMI_VIC takes its place");
    Update();
    check(vendorSlot.on && vendorSlot.payload[4] == 1 && logged == 1, "and holds it");
    Own(0, 0); Update();
    check(shared ? Is(&vendorSlot, over, overSize) : !vendorSlot.on && Silent(),
          "after it: nothing left to say, or the end again where the slot is shared");

    /* straight to HDR10, and to the HDMI_VIC of a 4K mode */
    Client(payload, size); Update();
    Client(NULL, 0); Hdr(HDR_NOW); Update();
    check(HdrGoes() && tv == TV_HDR, "straight to HDR10: its InfoFrame at once");
    Hdr(HDR_OVER); Update(); Hdr(SDR_NOW); Update();
    check(tv == TV_SDR && Is(&vendorSlot, over, overSize), "and after it the end");
    Client(payload, size); Update();
    Client(NULL, 0); Own(NVT_HDMI_VS_BYTE4_HDMI_VID_FMT_EXT, 3); Update();
    check(tv == TV_SDR && vendorSlot.payload[4] == 3 && Silent(), "straight to a 4K mode that has its own: that one alone");
    Hdr(HDR_NOW); Update();
    check(HdrGoes() && tv == TV_HDR, "HDR10 in that mode: its InfoFrame");
    Hdr(HDR_OVER); Update(); Hdr(SDR_NOW); Update();
    check(tv == TV_SDR && vendorSlot.on && vendorSlot.payload[4] == 3, "and after it the HDMI_VIC again");
    Own(0, 0);

    /* HDR10+ in between has its own slot and its own end */
    Client(payload, size); Update();
    Client(HDR10PLUS, 27); Hdr(HDR_NOW); Update();
    check(HdrGoes() && tv == TV_HDR, "straight to HDR10+: the HDR InfoFrame goes out");
    Client(NULL, 0); Hdr(HDR_OVER); Update(); Hdr(SDR_NOW); Update();
    check(tv == TV_SDR && Is(&vendorSlot, over, overSize), "and after it the end");
#if !LEGACY
    /* the low latency of a game console's display */
    dpy->allmCapable = TRUE;
    api->allmMode = NVKMS_ALLM_MODE_ENABLED_FORCED;
    Client(payload, size); Update();
    check(Is(&vendorSlot, payload, size), "with ALLM asked for: the client's InfoFrame first");
    Client(NULL, 0); Update();
    check(vendorSlot.on && vendorSlot.payload[0] == 0xD8 && tv == TV_SDR, "with ALLM asked for: its InfoFrame takes the place");
    api->allmMode = NVKMS_ALLM_MODE_DISABLED; Update();
    check(shared ? Is(&vendorSlot, over, overSize) : !vendorSlot.on && Silent(),
          "after it: nothing left to say, or the end again where the slot is shared");
#endif
}

static void FramePacking(int kind)
{
    /* NVKMS's own one of a 3D mode, and the 2D mode after it */
    Plug(kind);
    Own(NVT_HDMI_VS_BYTE4_HDMI_VID_FMT_3D, 0); Update();
    check(vendorSlot.on && (vendorSlot.payload[3] >> 5) == 2 && tv == TV_3D, "frame packing: its InfoFrame");
    Own(0, 0); Update();
    check(Is(&vendorSlot, NO_FORMAT, 4) && tv == TV_SDR && logged == 1, "the 2D mode after it says so");
    /* a display that has no 3D is never sent it */
    Plug(kind);
    dpy->parsedEdid.info.HDMI3DSupported = 0;
    Own(NVT_HDMI_VS_BYTE4_HDMI_VID_FMT_3D, 0); Update();
    Own(0, 0); Update();
    check(!vendorSlot.on && Silent(), "a display without 3D: nothing, before and after");
}

int main(void)
{
    static const char *const kinds[] = {"two slots", "one slot", "one slot and shared generic ones"};
    int kind;

    for (kind = 0; kind < (LEGACY ? 2 : 3); kind++) {
        where = kinds[kind];
        Never(kind);
        Ends(kind, "Dolby Vision", STANDARD, 27, DOLBY_OVER, 27, TV_DOLBY);
        Ends(kind, "Dolby Vision Low-Latency", LOW_LATENCY, 27, DOLBY_OVER, 27, TV_DOLBY);
        Ends(kind, "Dolby Vision as HDMI 1.4b has it", HDMI14B, 24, NO_FORMAT, 4, TV_DOLBY);
        Ends(kind, "3D side by side", SIDE_BY_SIDE, 6, NO_FORMAT, 4, TV_3D);
        Ends(kind, "3D top and bottom", TOP_BOTTOM, 5, NO_FORMAT, 4, TV_3D);
        FramePacking(kind);
    }
    check(linesOff == 0, "nothing could not be written");
    printf("%u checks, %u failed\n", checks, failed);
    if (failed == 0) {
        printf("PASSED\n");
    }
    return failed != 0;
}
