/*
 * SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * What nvidia-drm says of a DisplayPort to HDMI converter, and when it refuses Dolby Vision through it (run-nvkms.sh, stage
 * dpconverter): the functions of nvidia-drm-connector.c, cut out by dp_converter.py, with the header that i915 and amdgpu go
 * by. In place of the kernel, a connector whose properties can be read back.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t u8, NvU8;
typedef uint32_t NvU32;
typedef unsigned char NvBool;
#include "drm_dvbridge_pcon.h"

/* include/drm/display/drm_dp.h, by the DisplayPort specification */
#define DP_DPCD_REV 0x000
#define DP_DPCD_REV_11 0x11
#define DP_DPCD_REV_13 0x13
#define DP_DOWNSTREAMPORT_PRESENT 0x005
#define DP_DWN_STRM_PORT_PRESENT (1 << 0)
#define DP_MAIN_LINK_CHANNEL_CODING 0x006
#define DP_CAP_ANSI_128B132B (1 << 1)
#define DP_DS_PORT_TYPE_MASK (7 << 0)
#define DP_DS_PORT_TYPE_HDMI 3
#define DP_CONVERSION_TO_YCBCR420_ENABLE (1 << 0)
#define DP_PCON_ENABLE_DSC_ENCODER (1 << 0)
#define DP_CONVERSION_TO_YCBCR422_ENABLE (1 << 1)
#define DP_CONVERSION_RGB_YCBCR_MASK (7 << 4)

/* ------------------------------------------------------------------------------------------------ the kernel */
enum { NVKMS_CONNECTOR_SIGNAL_FORMAT_TMDS = 1, NVKMS_CONNECTOR_SIGNAL_FORMAT_DP = 2 };
struct edid { u8 bytes[128]; };
struct drm_dvbridge_sink { bool standard, low_latency; };
struct drm_property_blob { size_t length; void *data; };
struct drm_property { int id; };
struct drm_mode_object { int id; };
struct drm_device { int x; };
struct drm_connector {
    struct drm_mode_object base;
    const char *name;
    struct drm_device *dev;
    struct { bool is_hdmi, has_hdmi_infoframe; } display_info;
};
struct drm_connector_state { void *hdr_output_metadata; };
struct nv_drm_encoder { int signal_format; NvU32 hDisplay; };
struct nv_drm_device { struct drm_device dev; void *pDevice; struct drm_property *nv_connector_dv_converter_property, *nv_connector_dv_converter_id_property; };
struct nv_drm_connector {
    struct drm_connector base;
    struct nv_drm_encoder *nv_detected_encoder;
    struct edid *edid;
    size_t edid_size;
    struct {
        bool offered, converts, standard, low_latency, warned;
        enum drm_dvbridge_pcon_verdict verdict;
        struct drm_property_blob *id_blob;
        enum drm_dvbridge_pcon_verdict logged;
        bool logged_converts;
        u8 logged_id[DRM_DVBRIDGE_PCON_ID_SIZE];
    } dv_converter;
};
struct nv_drm_connector_state { struct drm_connector_state base; bool hdmi_dv_low_latency, hdmi_dv_hdmi14b; struct drm_property_blob *hdr10plus_vsif; };
#define to_nv_device(d) ((struct nv_drm_device *)(d))

static struct drm_property verdictProperty = {1}, idProperty = {2};
static int verdictNow, sets, blobs, lines, asked;
static char lastRegs[256];
static struct drm_dvbridge_sink tv;
static int nv_drm_dvbridge_pcon_module_param = -1;

static void drm_object_property_set_value(struct drm_mode_object *o, struct drm_property *p, uint64_t v)
{
    if (p == &verdictProperty) {
        verdictNow = (int)v;
        sets++;
    }
}
static void drm_property_replace_global_blob(struct drm_device *dev, struct drm_property_blob **now, size_t length, const void *data,
                                             struct drm_mode_object *o, struct drm_property *p)
{
    struct drm_property_blob *b = NULL;

    if (length) {
        b = calloc(1, sizeof(*b));
        b->length = length;
        b->data = malloc(length);
        memcpy(b->data, data, length);
    }
    if (*now) {
        free((*now)->data);
        free(*now);
    }
    *now = b;
    blobs += p == &idProperty;
}
static void drm_dvbridge_edid_read(const u8 *edid, size_t size, struct drm_dvbridge_sink *sink) { *sink = size == 128 && edid[0] == 0xFF ? tv : (struct drm_dvbridge_sink){0}; }
static bool drm_dvbridge_sink_takes(const struct drm_dvbridge_sink *sink, bool low_latency) { return low_latency ? sink->low_latency : sink->standard; }

static void Log(int id, const char *name, const char *place, const char *who, int ouiSize, const u8 *oui, int nameSize, const u8 *deviceId, int hw,
                int hwMinor, int sw, int swMinor, int rev, int revMinor, const NvU8 *control, const char *verdict, const char *why, const char *regs)
{
    lines++;
    snprintf(lastRegs, sizeof(lastRegs), "%s|%d%d|%.*s|%d.%d|%s|%s", who, ouiSize, oui[1], nameSize, (const char *)deviceId, rev, revMinor, verdict, regs);
}
#define NV_DRM_DEV_LOG_INFO(dev, format, ...) Log(__VA_ARGS__)

struct NvKmsKapiHadesDpConverter;
static NvBool Ask(void *device, NvU32 display, struct NvKmsKapiHadesDpConverter *converter);
struct Kms { NvBool (*getDisplayDpConverter)(void *device, NvU32 display, struct NvKmsKapiHadesDpConverter *converter); };
static const struct Kms kms = {Ask}, *nvKms = &kms;

#include "dp_converter_drm.inc"

static struct NvKmsKapiHadesDpConverter port;
static NvBool answers = 1;
static NvBool Ask(void *device, NvU32 display, struct NvKmsKapiHadesDpConverter *converter)
{
    asked++;
    *converter = port;
    return answers && display == 0x100;
}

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

static struct nv_drm_device device = {.nv_connector_dv_converter_property = &verdictProperty, .nv_connector_dv_converter_id_property = &idProperty};
static struct nv_drm_encoder dp = {NVKMS_CONNECTOR_SIGNAL_FORMAT_DP, 0x100}, tmds = {NVKMS_CONNECTOR_SIGNAL_FORMAT_TMDS, 0x200};
static struct edid edid = {{0xFF}};
static struct nv_drm_connector c;

static const struct NvKmsKapiHadesDpConverter BRANCH = {
    .caps = {0x14, 0x1e, 0x84, 0x80, 0x01, 0x11, 0x01, 0x81}, .ports = {0x0b, 0x78, 0x01, 0x05, 9, 9, 9, 9},
    .id = {0x00, 0x1c, 0xf8, '1', '7', '5', 'I', 'X', 0, 0x10, 7, 3}, .controlRead = 1, .packets = 1, .read = 1};

static void Plug(void)
{
    drm_property_replace_global_blob(NULL, &c.dv_converter.id_blob, 0, NULL, NULL, NULL);
    memset(&c, 0, sizeof(c));
    c.base.dev = &device.dev;
    c.base.name = "DP-1";
    c.base.display_info.is_hdmi = c.base.display_info.has_hdmi_infoframe = true;
    c.nv_detected_encoder = &dp;
    c.edid = &edid;
    c.edid_size = sizeof(edid);
    c.dv_converter.offered = true;
    tv = (struct drm_dvbridge_sink){.standard = true};
    port = BRANCH;
    answers = 1;
    nv_drm_dvbridge_pcon_module_param = -1;
    verdictNow = sets = blobs = lines = asked = 0;
}
static const u8 *Id(void) { return c.dv_converter.id_blob ? c.dv_converter.id_blob->data : (const u8 *)""; }

static void Identity(void)
{
    static const u8 want[47] = {2, 1, 0x14, 0x00, 0x1c, 0xf8, '1', '7', '5', 'I', 'X', 0, 0x10, 7, 3, 0,
                                0x14, 0x1e, 0x84, 0x80, 0x01, 0x11, 0x01, 0x81, 0, 0, 0, 0, 0, 0, 0,
                                0x0b, 0x78, 0x01, 0x05};
    int i;

    where = "a converter that declares itself";
    Plug();
    nv_drm_connector_update_dv_converter(&c, true);
    check(verdictNow == DRM_DVBRIDGE_PCON_UNLISTED, "unlisted: only for user space that asks for it");
    check(c.dv_converter.id_blob && c.dv_converter.id_blob->length == 47 && memcmp(Id(), want, 47) == 0,
          "its 47 bytes, those of i915 and amdgpu, with the ports that it declares and no more");
    check(!c.dv_converter.converts && lines == 1 && strstr(lastRegs, "branch|328|175IX|1.4|unlisted|") == lastRegs, "and the log says it");
    for (i = 0; i < 3; i++) {
        nv_drm_connector_update_dv_converter(&c, true);
    }
    check(sets == 1 && blobs == 1 && lines == 1, "the same one at each detect: nothing changes for user space, nor is said again");
    port.id[11] = 4;
    nv_drm_connector_update_dv_converter(&c, true);
    check(blobs == 2 && lines == 2 && Id()[14] == 4 && sets == 1, "another firmware is another converter");
    port.control[2] = 0x01;
    nv_drm_connector_update_dv_converter(&c, true);
    check(c.dv_converter.converts && lines == 3 && strstr(lastRegs, "says that it converts") == NULL && strstr(lastRegs, "converts or compresses"),
          "one that compresses is known by its registers, and the log says so");
    nv_drm_connector_update_dv_converter(&c, false);
    check(verdictNow == DRM_DVBRIDGE_PCON_NONE && !c.dv_converter.id_blob && !c.dv_converter.converts, "gone: none, and no identity");
    port.control[2] = 0;
    nv_drm_connector_update_dv_converter(&c, true);
    check(verdictNow == DRM_DVBRIDGE_PCON_UNLISTED && c.dv_converter.id_blob && lines == 4, "back: said again");

    where = "the list of converters";
    Plug();
    memcpy(port.id, (const u8[12]){0x2b, 0x02, 0xf0, 'C', 'H', '7', '2', '1', '8', 0x44, 136, 13}, 12);
    nv_drm_connector_update_dv_converter(&c, true);
    check(verdictNow == DRM_DVBRIDGE_PCON_UNLISTED, "one seen behind Intel and AMD was not seen behind NVIDIA: the user tries it first");

    where = "the parameter";
    Plug();
    nv_drm_dvbridge_pcon_module_param = 1;
    nv_drm_connector_update_dv_converter(&c, true);
    check(verdictNow == DRM_DVBRIDGE_PCON_FORCED, "1: taken as verified");
    Plug();
    nv_drm_dvbridge_pcon_module_param = 0;
    nv_drm_connector_update_dv_converter(&c, true);
    check(verdictNow == DRM_DVBRIDGE_PCON_NONE && !c.dv_converter.id_blob, "0: none");
}

static void Ways(void)
{
    where = "the way to the display";
    Plug();
    port.caps[5] = 0;
    memset(port.ports, 0, sizeof(port.ports));
    nv_drm_connector_update_dv_converter(&c, true);
    check(verdictNow == DRM_DVBRIDGE_PCON_UNLISTED && Id()[1] == DRM_DVBRIDGE_PCON_WHERE_HIDDEN && strstr(lastRegs, "sink|") == lastRegs,
          "a cable that answers as the display");
    Plug();
    port.caps[5] = 0;
    tv = (struct drm_dvbridge_sink){.low_latency = true};
    nv_drm_connector_update_dv_converter(&c, true);
    check(verdictNow == DRM_DVBRIDGE_PCON_UNLISTED && Id()[1] == DRM_DVBRIDGE_PCON_WHERE_HIDDEN, "to a display that takes Low-Latency only too");
    Plug();
    port.caps[5] = 0;
    tv = (struct drm_dvbridge_sink){.standard = false};
    nv_drm_connector_update_dv_converter(&c, true);
    check(verdictNow == DRM_DVBRIDGE_PCON_NONE, "a display without Dolby Vision is not taken for one");
#define NONE(change, what) do { Plug(); change; nv_drm_connector_update_dv_converter(&c, true); \
        check(verdictNow == DRM_DVBRIDGE_PCON_NONE && !c.dv_converter.id_blob && lines == 0, what); } while (0)
    NONE(port.ports[0] = 0x09, "a converter to VGA");
    NONE(port.ports[0] = 0x0a, "a converter to DVI");
    NONE(port.caps[6] |= 0x02, "a port of 128b/132b");
    NONE(c.base.display_info.is_hdmi = false, "a display whose EDID is not of HDMI");
    NONE(port.caps[0] = 0x10, "a DPCD of 1.0, which does not say what its ports are");
    NONE(port.read = 0, "a DPCD that was not read (a display of an MST hub)");
    NONE(port.packets = 0, "a GPU without slots for the packets");
    NONE(answers = 0, "an NVKMS that does not say");
    NONE(c.edid = NULL, "no EDID");
    NONE(c.nv_detected_encoder = &tmds, "the TMDS output of the port");
    check(asked == 0, "whose converter is asked of nobody");
    NONE(c.nv_detected_encoder = NULL, "no display");
    Plug();
    c.dv_converter.offered = false;
    nv_drm_connector_update_dv_converter(&c, true);
    check(sets == 0 && blobs == 0 && asked == 0, "a connector without the properties is left alone");

    where = "the control registers";
    Plug();
    port.controlRead = 0;
    nv_drm_connector_update_dv_converter(&c, true);
    check(c.dv_converter.converts && strstr(lastRegs, "could not be read"), "not read: as if it converted, and the log says why");
    Plug();
    port.controlRead = 0;
    port.caps[0] = 0x12;
    nv_drm_connector_update_dv_converter(&c, true);
    check(!c.dv_converter.converts, "a DPCD before 1.3 has none");
    {
        unsigned i, bits = 0;

        for (i = 0; i < 24; i++) {
            Plug();
            port.control[i / 8] = 1 << (i % 8);
            nv_drm_connector_update_dv_converter(&c, true);
            bits |= (unsigned)c.dv_converter.converts << i;
        }
        check(bits == 0x730100, "4:2:0, 4:2:2, its DSC encoder and RGB to YCbCr: the ones that NVKMS looks at");
    }
}

static void Refused(void)
{
    struct nv_drm_connector_state s;
    struct drm_property_blob plus;
    const char *why;

    where = "a commit";
    memset(&s, 0, sizeof(s));
#define WHY(change, text, what) do { Plug(); memset(&s, 0, sizeof(s)); nv_drm_connector_update_dv_converter(&c, true); change; \
        why = nv_drm_connector_dv_converter_why(&c, &s); check(text ? why && strstr(why, text ? text : "") : !why, what); } while (0)
    WHY((void)0, (const char *)NULL, "Dolby Vision Standard through a converter passes");
    WHY(c.dv_converter.offered = false, "before RTX 40", "not on a GPU without the slots");
    WHY(nv_drm_connector_update_dv_converter(&c, false), "DVBRIDGE_DV_CONVERTER none", "not to a DisplayPort display");
    WHY(c.base.display_info.has_hdmi_infoframe = false, "takes no HDMI InfoFrames", "not to a display that takes no InfoFrames");
    WHY(c.dv_converter.converts = true, "convert or compress", "not through a converter that converts");
    WHY(s.hdmi_dv_low_latency = true, "does not take Dolby Vision Low-Latency", "not in Low-Latency to a display that takes Standard only");
    WHY((tv.low_latency = true, nv_drm_connector_update_dv_converter(&c, true), s.hdmi_dv_low_latency = true), (const char *)NULL,
        "Low-Latency to a display that takes both passes");
    WHY((tv = (struct drm_dvbridge_sink){.low_latency = true}, nv_drm_connector_update_dv_converter(&c, true)), "does not take Dolby Vision Standard",
        "not in Standard to a display that takes Low-Latency only");
    WHY((tv = (struct drm_dvbridge_sink){.low_latency = true}, nv_drm_connector_update_dv_converter(&c, true), s.hdmi_dv_low_latency = true),
        (const char *)NULL, "in Low-Latency to it");
    WHY(s.hdmi_dv_hdmi14b = true, "HDMI 1.4b", "not with the signal of HDMI 1.4b");
    WHY(s.base.hdr_output_metadata = &s, "HDR", "not with HDR metadata");
    WHY(s.hdr10plus_vsif = &plus, "HDR10+", "not with HDR10+");
}

int main(void)
{
    Identity();
    Ways();
    Refused();
    printf("%u checks, %u failed\n", checks, failed);
    return failed ? 1 : 0;
}
