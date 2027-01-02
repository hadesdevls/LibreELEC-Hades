/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2027 LibreELEC Hades
 *
 * Another list of a display's sound, without a mode set (run-nvkms.sh, stage audioeld): nvHdmiDpUpdateAudioEld() of the
 * tree, all of nvkms-hdmi.c as it is, on a head whose display gives another EDID. In place of RM, what it is told of the
 * audio of each connector; what it has to be told is what a mode set tells it, by NVKMS's own functions.
 */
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

/* ------------------------------------------------------------------------------------------------ RM */
static NV0073_CTRL_DFP_SET_ELD_AUDIO_CAP_PARAMS told[16];
static unsigned tells, logged;
static int awake;
NVEvoGlobal nvEvoGlobal;

NvU32 nvRmApiControl(NvU32 hClient, NvU32 hObject, NvU32 cmd, void *pParams, NvU32 size)
{
    if (cmd == NV2080_CTRL_CMD_OS_UNIX_AUDIO_DYNAMIC_POWER) {
        awake = !((NV2080_CTRL_OS_UNIX_AUDIO_DYNAMIC_POWER_PARAMS *)pParams)->bEnter;
    } else if (cmd == NV0073_CTRL_CMD_DFP_SET_ELD_AUDIO_CAPS) {
        check(awake, "the audio device is awake when it is told");
        check(tells < 16, "it is not told for ever");
        told[tells++ % 16] = *(NV0073_CTRL_DFP_SET_ELD_AUDIO_CAP_PARAMS *)pParams;
    } else {
        check(0, "nothing else of the output is touched");
    }
    return NVOS_STATUS_SUCCESS;
}
void nvEvoLogDisp(const NVDispEvoRec *pDispEvo, NVEvoLogType type, const char *fmt, ...) { logged++; }
void *nvkms_memcpy(void *d, const void *s, size_t n) { return memcpy(d, s, n); }
void *nvkms_memset(void *d, NvU8 c, size_t n) { return memset(d, c, n); }
int nvkms_memcmp(const void *a, const void *b, size_t n) { return memcmp(a, b, n); }
size_t nvkms_strlen(const char *s) { return strlen(s); }
enum NVDpLinkMode nvDPGetActiveLinkMode(NVDPLibConnectorPtr p) { return NV_DP_LINK_MODE_SST; }

/* ------------------------------------------------------------------------------------------------ a display */
static NVDevEvoRec *dev;
static NVDispEvoRec *disp;
static NVDpyEvoRec *dpy;
static NVConnectorEvoRec *connector, *another;
static NVDispHeadStateEvoRec *head;
static NVEvoHAL hal;

/* the sound of a TV: stereo, no 88.2 nor 176.4 kHz; and that of the receiver before it */
static const NVT_3BYTES TV[] = {{0x09, 0x57, 0x07}, {0x15, 0x07, 0x50}};
static const NVT_3BYTES RECEIVER[] = {{0x0F, 0x7F, 0x07}, {0x15, 0x07, 0x50}, {0x67, 0x7E, 0x03}};

static void Says(const NVT_3BYTES *list, unsigned count, int speakers)
{
    NVT_EDID_CEA861_INFO *p = &dpy->parsedEdid.info.ext861;

    memset(p, 0, sizeof(*p));
    p->revision = NVT_CEA861_REV_F;
    p->total_vsdb = 1;
    p->vsdb[0].ieee_id = NVT_CEA861_HDMI_IEEE_ID;
    memcpy(p->audio, list, count * sizeof(*list));
    p->speaker[0].byte1 = speakers;
    dpy->parsedEdid.valid = TRUE;
}

static void Plug(int headIndex, int dp)
{
    free(dev); free(disp); free(dpy); free(connector); free(another);
    dev = calloc(1, sizeof(*dev)); disp = calloc(1, sizeof(*disp)); dpy = calloc(1, sizeof(*dpy));
    connector = calloc(1, sizeof(*connector)); another = calloc(1, sizeof(*another));
    dev->hal = &hal;
    dev->numHeads = 4;
    dev->pSubDevices[0] = calloc(1, sizeof(*dev->pSubDevices[0]));
    disp->pDevEvo = dev;
    connector->pDispEvo = another->pDispEvo = disp;
    connector->type = NVKMS_CONNECTOR_TYPE_HDMI;
    connector->signalFormat = NVKMS_CONNECTOR_SIGNAL_FORMAT_TMDS;
    connector->legacyType = NV0073_CTRL_SPECIFIC_DISPLAY_TYPE_DFP;
    if (dp) {
        connector->pDpLibConnector = (void *)connector;
    }
    dpy->pDispEvo = disp;
    dpy->pConnectorEvo = connector;
    dpy->hdmiCapable = TRUE;
    dpy->id = nvNvU32ToDpyId(0x100);
    head = &disp->headState[headIndex];
    head->pConnectorEvo = connector;
    head->activeRmId = 0x100;
    Says(TV, 2, 0x01);
    nvHdmiDpConstructHeadAudioState(head->activeRmId, dpy, &head->audio);
    check(head->audio.enabled, "the mode set has the sound of the TV");
    tells = logged = 0;
}

static int Ctrl(unsigned i, int pd, int eldv)
{
    return told[i].ctrl == (DRF_NUM(0073_CTRL, _DFP_ELD_AUDIO_CAPS, _CTRL_PD, pd) |
                            DRF_NUM(0073_CTRL, _DFP_ELD_AUDIO_CAPS, _CTRL_ELDV, eldv));
}

/* RM has the list of the display as a mode set gives it, and had none for a moment */
static void Given(void)
{
    NVDispHeadAudioStateEvoRec now;

    nvHdmiDpConstructHeadAudioState(head->activeRmId, dpy, &now);
    check(tells == 2 && Ctrl(0, 1, 0) && told[0].numELDSize == 0, "the old list goes first");
    check(tells == 2 && Ctrl(1, 1, 1) && told[1].numELDSize == now.eld.size &&
          !memcmp(told[1].bufferELD, now.eld.buffer, sizeof(now.eld.buffer)) &&
          told[1].maxFreqSupported == now.maxFreqSupported, "the new one is that of a mode set");
    check(tells == 2 && told[0].displayId == 0x100 && told[1].displayId == 0x100 &&
          told[0].deviceEntry == 0 && told[1].deviceEntry == 0, "for the display of the head");
    check(!memcmp(&head->audio, &now, sizeof(now)) && connector->audioDevEldCase[0] == NV_ELD_POST_MODESET,
          "and the head has it, for the end of its mode");
    check(logged == 1, "the kernel log says it once");
    tells = logged = 0;
}

static void Nothing(const char *what)
{
    check(!tells && !logged, what);
    tells = logged = 0;
}

int main(void)
{
    for (int dp = 0; dp < 2; dp++) {
        for (int h = 0; h < 4; h += 3) {
            where = dp ? "DisplayPort" : "HDMI";
            Plug(h, dp);
            nvHdmiDpUpdateAudioEld(dpy);
            Nothing("the same list is not given again");

            Says(RECEIVER, 3, 0x4F);
            nvHdmiDpUpdateAudioEld(dpy);
            Given();
            nvHdmiDpUpdateAudioEld(dpy);
            Nothing("nor is the new one");

            Says(RECEIVER, 0, 0);
            nvHdmiDpUpdateAudioEld(dpy);
            Nothing("an EDID without sound waits");
            dpy->parsedEdid.info.ext861.basic_caps = NVT_CEA861_CAP_BASIC_AUDIO;
            nvHdmiDpUpdateAudioEld(dpy);
            Nothing("one that names no format waits");
            memset(&dpy->parsedEdid, 0, sizeof(dpy->parsedEdid));
            nvHdmiDpUpdateAudioEld(dpy);
            Nothing("an EDID that cannot be read waits");
            Says(RECEIVER, 3, 0x4F);
            nvHdmiDpUpdateAudioEld(dpy);
            Nothing("and the same list after it is the one that the head has");

            Says(RECEIVER, 3, 0x0F);
            nvHdmiDpUpdateAudioEld(dpy);
            Given();
            Says(TV, 2, 0x01);
            nvHdmiDpUpdateAudioEld(dpy);
            Given();

            /* not its head, a head without sound, and a hub */
            Says(RECEIVER, 3, 0x4F);
            head->pConnectorEvo = another;
            nvHdmiDpUpdateAudioEld(dpy);
            Nothing("the head of another display is left alone");
            head->pConnectorEvo = NULL;
            nvHdmiDpUpdateAudioEld(dpy);
            Nothing("no head drives it");
            head->pConnectorEvo = connector;
            head->audio.enabled = FALSE;
            nvHdmiDpUpdateAudioEld(dpy);
            Nothing("a head without sound has it from its next mode set");
            head->audio.enabled = TRUE;
            disp->displayPortMSTIds = nvAddDpyIdToDpyIdList(dpy->id, nvEmptyDpyIdList());
            nvHdmiDpUpdateAudioEld(dpy);
            Nothing("a display behind a hub waits");
        }
    }
    printf("%u checks, %u failed\n", checks, failed);
    return failed ? 1 : 0;
}
