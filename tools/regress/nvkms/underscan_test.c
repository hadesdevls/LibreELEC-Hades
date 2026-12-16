/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 LibreELEC Hades
 *
 * LibreELEC Hades: host test of the scan information (S1S0) of the AVI InfoFrame of NVKMS
 * (nvidia-open-kernel-modules-9088, nvidia-legacy-open-9102: nvHadesAviUnderscanned() of nvkms-hades.h), with the
 * AVI InfoFrames built by NVIDIA's own code of the tree, as content_type_test.c builds them, for the CTA modes of the
 * LG C5 (VIC 93, 3840x2160 at 24 Hz, and VIC 97, at 60 Hz) parsed from its EDID as the TCL bar repeats it.
 * SendVideoInfoFrame() sets S1S0 to underscanned where nvHadesAviUnderscanned() says so, from the Dolby Vision test of
 * the vendor InfoFrame of the head and nvidia-modeset.hades_avi_underscan.
 *
 * For each case: S1S0 (byte 1 bits 1:0), and every other byte as NVKMS makes it by itself. The rule before the patch
 * (no data, whatever the head sends) is run too and must differ where the patch changes something.
 *
 * Built as content_type_test.c is (run-nvkms.sh, build_ct).
 */
#include <stddef.h> /* (nvkms-hades.h uses NULL and takes its types from nvtypes.h) */

#include <stdio.h>
#include <string.h>

#include "nvtiming.h"

#include "nvkms-hades.h"

static int fails, checks;
#define CHECK(cond, ...)                                                                                         \
    do {                                                                                                         \
        checks++;                                                                                                \
        if (!(cond)) {                                                                                           \
            fails++;                                                                                             \
            printf("FAIL (line %d): ", __LINE__);                                                                \
            printf(__VA_ARGS__);                                                                                 \
            printf("\n");                                                                                        \
        }                                                                                                        \
    } while (0)

/* The EDID of the LG C5 as the TCL Q85H Pro repeats it (read by a Homatics R 4K Plus on 2026-11-24, serial 01010101) */
static const char *C5 =
    "00ffffffffffff001e6dcd83010101010123010380a05a780aee91a3544c99260f5054a1080031404540614071408180d1c0010101"
    "0108e80030f2705a80b0588a0040846300001e6fc200a0a0a055503020350040846300001e000000fd0018781eff77000a20202020"
    "2020000000fc004c472054562053534352320a200199020376f15d616076756665dbda101f04130514030212202122155d5e5f6263"
    "643f4038097f070f7f076754075704031507503d07c05f7e035f7e01836f0f0c6e030c002100b8442c0080010203046dd85dc4017880"
    "5b022878c33305e200cfe305c000e3060d01e20fffeb0146d0002a2c03b9865d6c0000000000000000005a";

/* the payloads of the vendor InfoFrames of Hades' transport: Dolby Standard, Dolby Low-Latency, HDMI 1.4b Dolby
 * Vision; and the HDMI vendor InfoFrame of a mode named by its HDMI_VIC (2160p24), which is no Dolby Vision */
static const NvU8 DOLBY_STD[27] = {0x46, 0xD0, 0x00, 0x02};
static const NvU8 DOLBY_LL[27] = {0x46, 0xD0, 0x00, 0x03};
static const NvU8 HDMI14B_DV[24] = {0x03, 0x0C, 0x00, 0x20, 0x03};
static const NvU8 HDMI_VIC[5] = {0x03, 0x0C, 0x00, 0x20, 0x03};

/* (nvHadesIsDolbyVisionVsif() of 620 takes the payload, nvHadesVsifIsDolbyVision() of 580 the metadata) */
#if defined(NV_HADES_DV_HDMI14B_PAYLOAD_SIZE)
static NvBool Dolby(const NvU8 *p, NvU32 n) { return nvHadesIsDolbyVisionVsif(p, n); }
#else
static NvBool Dolby(const NvU8 *p, NvU32 n)
{
    struct NvKmsHdmiVsifMetadata m;
    memset(&m, 0, sizeof(m));
    memcpy(m.payload, p, n);
    m.payloadSize = n;
    return nvHadesVsifIsDolbyVision(&m);
}
#endif

static NVT_EDID_INFO edid;

/* The AVI InfoFrame of a CTA mode as NVKMS makes it (RGB 8 bpc), with the scan information of the patch where newRule
 * (nvHadesAviUnderscanned(), as SendVideoInfoFrame() calls it), else as before it (NVKMS's own) */
static NVT_VIDEO_INFOFRAME Avi(NvU32 vic, NvBool dolby, NvBool always, NvBool newRule)
{
    NVT_TIMING timing;
    NVT_VIDEO_INFOFRAME_CTRL ctrl;
    NVT_VIDEO_INFOFRAME frame;

    memset(&timing, 0, sizeof(timing));
    memset(&ctrl, NVT_INFOFRAME_CTRL_DONTCARE, sizeof(ctrl));
    memset(&frame, 0, sizeof(frame));
    CHECK(NvTiming_EnumCEA861bTiming(vic, &timing) == NVT_STATUS_SUCCESS, "VIC %u enumerated", vic);
    CHECK(NvTiming_ConstructVideoInfoframeCtrl(&timing, &ctrl) == NVT_STATUS_SUCCESS, "controls of VIC %u", vic);
    ctrl.color_space = NVT_VIDEO_INFOFRAME_BYTE1_Y1Y0_RGB;
    if (newRule && nvHadesAviUnderscanned(dolby, always))
        ctrl.scan_info = NV_HADES_AVI_S1S0_UNDERSCANNED;
    CHECK(NvTiming_ConstructVideoInfoframe(&edid, &ctrl, NULL, &frame) == NVT_STATUS_SUCCESS, "AVI of VIC %u", vic);
    return frame;
}

static int Scan(const NVT_VIDEO_INFOFRAME *f) { return f->byte1 & 3; }

/* every byte but byte 1 bits 1:0 the same */
static int SameButScan(const NVT_VIDEO_INFOFRAME *a, const NVT_VIDEO_INFOFRAME *b)
{
    NVT_VIDEO_INFOFRAME x = *a, y = *b;
    x.byte1 &= 0xFC;
    y.byte1 &= 0xFC;
    return memcmp(&x, &y, sizeof(x)) == 0;
}

int main(void)
{
    NvU8 raw[256];
    size_t i;
    static const struct {
        const char *name;
        int vsif; /* 0 none, 1 Dolby Standard, 2 Dolby Low-Latency, 3 HDMI 1.4b Dolby Vision, 4 HDMI_VIC only */
        NvBool always; /* nvidia-modeset.hades_avi_underscan */
        int scan;
    } cases[] = {
        /* the parameter off (its default): NVKMS's own, no data, but with Dolby Vision */
        {"SDR or HDR, parameter off", 0, NV_FALSE, 0},
        {"the HDMI_VIC vendor InfoFrame of the mode, parameter off", 4, NV_FALSE, 0},
        {"Dolby Vision Standard (TV-led), parameter off", 1, NV_FALSE, 2},
        {"Dolby Vision Low-Latency, parameter off", 2, NV_FALSE, 2},
        {"Dolby Vision over HDMI 1.4b, parameter off", 3, NV_FALSE, 2},
        /* the parameter on: underscanned with every picture */
        {"SDR or HDR, parameter on", 0, NV_TRUE, 2},
        {"the HDMI_VIC vendor InfoFrame of the mode, parameter on", 4, NV_TRUE, 2},
        {"Dolby Vision Standard (TV-led), parameter on", 1, NV_TRUE, 2},
    };
    const NvU32 vics[] = {93, 97};
    int differs = 0;

    CHECK(NV_HADES_AVI_S1S0_UNDERSCANNED == NVT_VIDEO_INFOFRAME_BYTE1_S1S0_UNDERSCANNED,
          "underscanned is the value of S1S0 that the timing code names so");
    for (i = 0; i < 256; i++) {
        unsigned int b;
        sscanf(C5 + 2 * i, "%2x", &b);
        raw[i] = (NvU8)b;
    }
    memset(&edid, 0, sizeof(edid));
    CHECK(NvTiming_ParseEDIDInfo(raw, sizeof(raw), &edid) == NVT_STATUS_SUCCESS, "the EDID of the C5 parsed");

    for (size_t v = 0; v < sizeof(vics) / sizeof(vics[0]); v++) {
        const NVT_VIDEO_INFOFRAME own = Avi(vics[v], NV_FALSE, NV_FALSE, NV_FALSE);

        CHECK(Scan(&own) == 0, "NVKMS's own AVI of VIC %u says no data of the scan", vics[v]);
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            const NvU8 *p = cases[i].vsif == 1   ? DOLBY_STD
                            : cases[i].vsif == 2 ? DOLBY_LL
                            : cases[i].vsif == 3 ? HDMI14B_DV
                                                 : HDMI_VIC;
            const NvU32 n = cases[i].vsif == 3   ? sizeof(HDMI14B_DV)
                            : cases[i].vsif == 4 ? sizeof(HDMI_VIC)
                                                 : sizeof(DOLBY_STD);
            const NvBool dolby = cases[i].vsif ? Dolby(p, n) : NV_FALSE;
            const NVT_VIDEO_INFOFRAME got = Avi(vics[v], dolby, cases[i].always, NV_TRUE);
            const NVT_VIDEO_INFOFRAME before = Avi(vics[v], dolby, cases[i].always, NV_FALSE);

            CHECK(dolby == (cases[i].vsif >= 1 && cases[i].vsif <= 3), "%s: the VSIF is %sone of Dolby Vision",
                  cases[i].name, cases[i].vsif >= 1 && cases[i].vsif <= 3 ? "" : "no ");
            printf("VIC %u, %s: AVI PB1-PB5 %02x %02x %02x %02x %02x, S1S0 %d\n", vics[v], cases[i].name, got.byte1,
                   got.byte2, got.byte3, got.byte4, got.byte5, Scan(&got));
            CHECK(Scan(&got) == cases[i].scan, "VIC %u, %s: S1S0 %d (wanted %d)", vics[v], cases[i].name, Scan(&got),
                  cases[i].scan);
            CHECK(SameButScan(&got, &own), "VIC %u, %s: every other byte as NVKMS makes it", vics[v], cases[i].name);
            /* the rule before: NVKMS's own whatever the head sends */
            CHECK(memcmp(&before, &own, sizeof(own)) == 0, "VIC %u, %s: before the patch, NVKMS's own AVI", vics[v],
                  cases[i].name);
            differs += memcmp(&before, &got, sizeof(got)) != 0;
        }
    }
    /* the rule before passes only the two cases where the AVI is NVKMS's own: it fails the other 6 of 8, twice */
    CHECK(differs == 12, "the rule before differs in %d cases (12 wanted)", differs);
    printf("%d checks, %d failures\n%s\n", checks, fails, fails ? "FAILED" : "PASSED");
    return fails ? 1 : 0;
}
