/* SPDX-License-Identifier: MIT
 * Copyright (C) 2026 LibreELEC Hades
 *
 * LibreELEC Hades: host test of NV_CONNECTOR_COLOR_FORMAT in nvidia-legacy-open (driver 580: nvidia-legacy-open-9100
 * and 9101), the colour format of an HDMI head as driver 620 has it:
 *  - NVKMS: nvHadesColorFormatToColorSpace() of nvkms-hades.h, the KAPI's colorFormat (a value of driver 620's
 *    NvKmsDpyAttributeRequestedColorFormatValue) in the head's request of the mode set (colorSpace and
 *    colorSpaceSpecified of NvKmsSetModeOneHeadRequest): "auto" leaves that request byte for byte as before;
 *  - nvidia-drm: nv_drm_connector_translate_color_format() (the value of the property in the KAPI) and
 *    nv_drm_connector_check_dv_output() (a state with Dolby Vision only with "auto" or RGB), with
 *    nv_drm_connector_state_has_dolby_vision() and nv_drm_vsif_is_dolby_hdmi14b(), with which it is called, and the
 *    enum of the property: taken from nvidia-drm-connector.c and nvidia-drm-connector.h of the tree as they are by
 *    run-nvkms.sh (color-format-enum.h, color-format-drm.h), and built here with stand-ins for the types of DRM.
 * The numbers of the values are checked against those of driver 620 (its nvkms-api-types.h and nvidia-drm-priv.h),
 * whose property Kodi takes by its name and the names of its values.
 *
 * Build against a patched tree T of nvidia-legacy-open, with X the folder of the two headers that run-nvkms.sh takes:
 *   gcc -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function -I X -I T/src/nvidia-modeset/include \
 *       -I T/src/common/sdk/nvidia/inc -I T/src/common/inc -I T/kernel-open/common/inc \
 *       -I T/src/nvidia-modeset/interface -I T/src/common/unix/common/inc -o t color_format_test.c && ./t
 */
#include <stddef.h> /* (nvkms-hades.h uses NULL and takes its types from nvtypes.h) */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "nvkms-hades.h"

#define EINVAL 22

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

/* stand-ins for the types of DRM, with the members that the functions taken from nvidia-drm read */
struct drm_property_blob {
    size_t length;
    void *data;
};

#include "color-format-enum.h"

struct nv_drm_connector_state {
    struct drm_property_blob *hdmi_vsif_metadata;
    bool hdmi_dv_low_latency;
    bool hdmi_dv_hdmi14b;
    enum nv_drm_connector_color_format color_format;
};

#include "color-format-drm.h"

#define FMT(x) NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_FORMAT_##x
#define CS(x) NV_KMS_DPY_ATTRIBUTE_REQUESTED_COLOR_SPACE_##x
#define DRMF(x) NV_DRM_CONNECTOR_COLOR_FORMAT_##x

/* the values of the KAPI (driver 620's) and the request of NVKMS that each must give */
static const struct {
    const char *name;
    NvU32 kapi;
    NvBool specified;
    enum NvKmsDpyAttributeRequestedColorSpaceValue colorSpace;
} KAPI[] = {
    { "RGB", FMT(RGB), NV_TRUE, CS(RGB) },
    { "YCbCr422", FMT(YCbCr422), NV_TRUE, CS(YCbCr422) },
    { "YCbCr444", FMT(YCbCr444), NV_TRUE, CS(YCbCr444) },
    { "UNKNOWN", FMT(UNKNOWN), NV_FALSE, CS(RGB) },
};

/* the values of the property and the value of the KAPI that each must give */
static const struct {
    const char *name;
    enum nv_drm_connector_color_format drm;
    NvU32 kapi;
} DRM[] = {
    { "auto", DRMF(AUTO), FMT(UNKNOWN) },
    { "RGB", DRMF(RGB), FMT(RGB) },
    { "YCbCr422", DRMF(YCbCr422), FMT(YCbCr422) },
    { "YCbCr444", DRMF(YCbCr444), FMT(YCbCr444) },
};

/* vendor InfoFrames: Dolby Vision Standard (OUI 00-D0-46), the signalling of HDMI 1.4b (OUI 00-0C-03, PB4 0x20, PB5
 * HDMI_VIC 1), HDR10+ (OUI 90-84-8B), and an HDMI one of a 3D layout (PB4 HDMI_Video_Format 3D, 0x40) */
static NvU8 VSIF_DOLBY[27] = { 0x46, 0xD0, 0x00, 0x02 };
static NvU8 VSIF_HDMI14B[24] = { 0x03, 0x0C, 0x00, 0x20, 0x01 };
static NvU8 VSIF_HDR10PLUS[27] = { 0x8B, 0x84, 0x90, 0x01 };
static NvU8 VSIF_HDMI3D[24] = { 0x03, 0x0C, 0x00, 0x40, 0x00 };

int main(void)
{
    size_t i, j;

    /* 1. the numbers of the values, as driver 620 has them; the first three, those of this release's colorSpace */
    CHECK((int)FMT(RGB) == 0, "RGB is not 0");
    CHECK((int)FMT(YCbCr422) == 1, "YCbCr422 is not 1");
    CHECK((int)FMT(YCbCr444) == 2, "YCbCr444 is not 2");
    CHECK((int)FMT(UNKNOWN) == 3, "UNKNOWN is not 3");
    CHECK((int)CS(RGB) == (int)FMT(RGB), "colorSpace RGB has another number");
    CHECK((int)CS(YCbCr422) == (int)FMT(YCbCr422), "colorSpace YCbCr422 has another number");
    CHECK((int)CS(YCbCr444) == (int)FMT(YCbCr444), "colorSpace YCbCr444 has another number");
    CHECK((int)DRMF(AUTO) == 0, "auto is not 0");
    CHECK((int)DRMF(RGB) == 1, "RGB is not 1");
    CHECK((int)DRMF(YCbCr422) == 2, "YCbCr422 is not 2");
    CHECK((int)DRMF(YCbCr444) == 3, "YCbCr444 is not 3");

    /* 2. the request of NVKMS for each value of the KAPI, from a request zeroed as the KAPI zeroes it */
    for (i = 0; i < sizeof(KAPI) / sizeof(KAPI[0]); i++) {
        struct NvKmsSetModeOneHeadRequest r, zero;
        NvBool ok;

        memset(&r, 0, sizeof(r));
        memset(&zero, 0, sizeof(zero));
        ok = nvHadesColorFormatToColorSpace(KAPI[i].kapi, &r.colorSpaceSpecified, &r.colorSpace);
        CHECK(ok, "%s: refused", KAPI[i].name);
        CHECK(r.colorSpaceSpecified == KAPI[i].specified, "%s: colorSpaceSpecified %d", KAPI[i].name,
              (int)r.colorSpaceSpecified);
        CHECK(r.colorSpace == KAPI[i].colorSpace, "%s: colorSpace %d", KAPI[i].name, (int)r.colorSpace);
        if (KAPI[i].kapi == FMT(UNKNOWN)) {
            CHECK(memcmp(&r, &zero, sizeof(r)) == 0, "auto: the request is not the one of before");
        }
    }
    {
        static const NvU32 bad[] = { 4, 5, 0x80, 0xFFFFFFFFu };

        for (i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
            NvBool specified = NV_FALSE;
            enum NvKmsDpyAttributeRequestedColorSpaceValue colorSpace = CS(RGB);

            CHECK(!nvHadesColorFormatToColorSpace(bad[i], &specified, &colorSpace), "%#x: taken", (unsigned)bad[i]);
        }
    }

    /* 3. the value of the KAPI for each value of the property */
    for (i = 0; i < sizeof(DRM) / sizeof(DRM[0]); i++) {
        NvU32 out = 0xDEAD;
        int ret = nv_drm_connector_translate_color_format(DRM[i].drm, &out);

        CHECK(ret == 0, "%s: %d", DRM[i].name, ret);
        CHECK(out == DRM[i].kapi, "%s: %u", DRM[i].name, (unsigned)out);
    }
    {
        NvU32 out = 0xDEAD;

        CHECK(nv_drm_connector_translate_color_format((enum nv_drm_connector_color_format)4, &out) == -EINVAL,
              "a value that the property does not have taken");
    }

    /* 4. from the property to the request of NVKMS: "auto" is the request of before, the others specified */
    for (i = 0; i < sizeof(DRM) / sizeof(DRM[0]); i++) {
        struct NvKmsSetModeOneHeadRequest r, want;
        NvU32 kapi = 0xDEAD;

        memset(&r, 0, sizeof(r));
        memset(&want, 0, sizeof(want));
        if (DRM[i].drm != DRMF(AUTO)) {
            want.colorSpaceSpecified = NV_TRUE;
            want.colorSpace = (DRM[i].drm == DRMF(RGB)) ? CS(RGB) :
                              (DRM[i].drm == DRMF(YCbCr422)) ? CS(YCbCr422) : CS(YCbCr444);
        }
        (void)nv_drm_connector_translate_color_format(DRM[i].drm, &kapi);
        (void)nvHadesColorFormatToColorSpace(kapi, &r.colorSpaceSpecified, &r.colorSpace);
        CHECK(memcmp(&r, &want, sizeof(r)) == 0, "%s: the request is not the one it must be", DRM[i].name);
    }

    /* 5. Dolby Vision only with "auto" or RGB; a state without it whatever the format */
    {
        struct drm_property_blob dolby = { sizeof(VSIF_DOLBY), VSIF_DOLBY };
        struct drm_property_blob hdmi14b = { sizeof(VSIF_HDMI14B), VSIF_HDMI14B };
        struct drm_property_blob hdr10plus = { sizeof(VSIF_HDR10PLUS), VSIF_HDR10PLUS };
        struct drm_property_blob hdmi3d = { sizeof(VSIF_HDMI3D), VSIF_HDMI3D };
        const struct {
            const char *name;
            struct nv_drm_connector_state s;
            bool dv;
        } STATES[] = {
            { "nothing", { NULL, false, false, DRMF(AUTO) }, false },
            { "Dolby VSIF", { &dolby, false, false, DRMF(AUTO) }, true },
            { "NV_HDMI_DV_LOW_LATENCY", { NULL, true, false, DRMF(AUTO) }, true },
            { "NV_HDMI_DV_HDMI14B", { NULL, false, true, DRMF(AUTO) }, true },
            { "Dolby Vision VSIF of HDMI 1.4b", { &hdmi14b, false, false, DRMF(AUTO) }, true },
            { "HDR10+ VSIF", { &hdr10plus, false, false, DRMF(AUTO) }, false },
            { "HDMI VSIF of a 3D layout", { &hdmi3d, false, false, DRMF(AUTO) }, false },
        };

        for (i = 0; i < sizeof(STATES) / sizeof(STATES[0]); i++) {
            const bool dv = nv_drm_connector_state_has_dolby_vision(&STATES[i].s);

            CHECK(dv == STATES[i].dv, "%s: Dolby Vision %d", STATES[i].name, (int)dv);
            for (j = 0; j < sizeof(DRM) / sizeof(DRM[0]); j++) {
                const bool refused = STATES[i].dv &&
                    ((DRM[j].drm == DRMF(YCbCr422)) || (DRM[j].drm == DRMF(YCbCr444)));
                const char *why = NULL;
                int ret = nv_drm_connector_check_dv_output(STATES[i].dv, DRM[j].drm, &why);

                CHECK(refused ? ((ret == -EINVAL) && (why != NULL) && (strstr(why, "NV_CONNECTOR_COLOR_FORMAT") != NULL))
                              : ((ret == 0) && (why == NULL)),
                      "%s with %s: %d (%s)", STATES[i].name, DRM[j].name, ret, why ? why : "-");
            }
        }
    }

    printf("%d checks, %d failed\n", checks, fails);
    printf("%s\n", fails ? "FAILED" : "PASSED");
    return fails ? 1 : 0;
}
