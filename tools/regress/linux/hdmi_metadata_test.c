// SPDX-License-Identifier: GPL-2.0-or-later
/* Exercise the HDMI fastset and audio callbacks against one transcoder. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef int intel_reg_t;
#define VIDEO_DIP_ENABLE_DRM_GLK 64
#define VIDEO_DIP_ENABLE_GMP_HSW 16
#define HDMI_PACKET_TYPE_GAMUT_METADATA 10
#define HDMI_INFOFRAME_TYPE_DRM 0x87
/* (the slot of the configuration, in which every case is run: its own, and the gamut metadata one) */
#define hsw_infoframe_enable(t) ((t) == HDMI_INFOFRAME_TYPE_DRM ? VIDEO_DIP_ENABLE_DRM_GLK : VIDEO_DIP_ENABLE_GMP_HSW)
#define intel_hdmi_drm_dip_type(dip) ((dip) == 1 ? HDMI_PACKET_TYPE_GAMUT_METADATA : HDMI_INFOFRAME_TYPE_DRM)
/* (one slot at a time; in several at once: hdmi_hdr_slot_test.c) */
#define for_each_intel_hdmi_drm_dip(t, dip) for ((t) = intel_hdmi_drm_dip_type(dip); (t); (t) = 0)
#define HDMI_INFOFRAME_SIZE(type) 30
#define INTEL_HDMI_DRM_DIP_DRM 2
#define INTEL_OUTPUT_HDMI 3
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))
#define HSW_TVIDEO_DIP_CTL(d, t) ((void)(d), (void)(t), 0)
#define intel_hdmi_infoframe_enable(t) ((t) == HDMI_INFOFRAME_TYPE_DRM ? 2u : 4u)
#define intel_crtc_has_type(s, t) ((s)->hdmi)
#define intel_hdmi_drm_dip(d) ((d)->slot)
#define to_intel_display(e) (&screen)
#define enc_to_dig_port(e) (e)
#define drm_warn_ratelimited(...) (++warnings)
#define intel_de_posting_read(d, reg) ((void)intel_de_read(d, reg))

struct intel_display { int slot; };
struct intel_encoder { void (*write_infoframe)(void); };
struct drm_connector_state { int unused; };
union hdmi_infoframe {
    struct { u8 type; } any;
    u8 data[30];
};
struct intel_crtc_state {
    int cpu_transcoder;
    bool hdmi, has_audio, has_infoframe;
    u8 hdmi_drm_dip;
    struct { u32 enable; union hdmi_infoframe drm; } infoframes;
};

static struct intel_display screen;
static struct intel_encoder port;
static struct intel_crtc_state state;
static u8 dip; /* hdmi_drm_dip of the configuration */
static u32 bit; /* ... and the enable bit of that slot */
static u32 control;
static u8 packet[32];
static int writes, reads, disables, warnings, audio, loss;
static bool stuck;

static u32 intel_de_read(struct intel_display *d, intel_reg_t reg)
{
    assert(d == &screen && reg == 0);
    reads++;
    return control;
}

static void intel_de_write(struct intel_display *d, intel_reg_t reg, u32 value)
{
    assert(d == &screen && reg == 0);
    control = value;
    disables++;
}

static int hdmi_infoframe_pack_only(const union hdmi_infoframe *frame, u8 *out, size_t n)
{
    assert(n == 30);
    memcpy(out, frame->data, n);
    return n;
}

static void hsw_read_infoframe(struct intel_encoder *e, const struct intel_crtc_state *s,
                               unsigned type, void *out, size_t n)
{
    assert(e == &port && s == &state && type == (unsigned)intel_hdmi_drm_dip_type(dip) && n == 32);
    reads++;
    memcpy(out, packet, n);
}

static void hsw_write_infoframe(void) {}
static void converter_write(void) {}

static void intel_hdmi_write_drm_infoframe(struct intel_encoder *e,
                                           const struct intel_crtc_state *s)
{
    const u8 *data = s->infoframes.drm.data;

    assert(e == &port && s == &state);
    if (!(s->infoframes.enable & intel_hdmi_infoframe_enable(intel_hdmi_drm_dip_type(dip))))
        return;
    writes++;
    if (stuck)
        return;
    memcpy(packet, data, 3);
    memcpy(packet + 4, data + 3, 27);
    control |= bit;
}

static void intel_audio_codec_enable(struct intel_encoder *e, const struct intel_crtc_state *s,
                                     const struct drm_connector_state *conn)
{
    assert(e == &port && s == &state && !conn);
    audio++;
    if (loss == 1)
        control &= ~bit;
    if (loss == 2)
        packet[4] ^= 1;
}

#include "metadata.inc"

static void setup(void)
{
    screen.slot = INTEL_HDMI_DRM_DIP_DRM;
    port.write_infoframe = hsw_write_infoframe;
    state = (struct intel_crtc_state){ .hdmi = true, .has_audio = true, .has_infoframe = true, .hdmi_drm_dip = dip };
    state.infoframes.enable = intel_hdmi_infoframe_enable(intel_hdmi_drm_dip_type(dip));
    u8 *data = state.infoframes.drm.data;
    data[0] = HDMI_INFOFRAME_TYPE_DRM;
    data[1] = 1;
    data[2] = 26;
    for (int i = 4; i < 30; i++)
        data[i] = 5 + 7 * i;
    for (int i = 0; i < 30; i++)
        if (i != 3)
            data[3] -= data[i];
    stuck = false;
    control = 0x381;
    bit = hsw_infoframe_enable(intel_hdmi_drm_dip_type(dip));
    intel_hdmi_write_drm_infoframe(&port, &state);
    writes = reads = disables = warnings = audio = loss = 0;
}

static void update(void)
{
    intel_hdmi_fastset_infoframes(&port, &state, NULL);
}

static void start_audio(void)
{
    intel_ddi_audio_enable(&port, &state, NULL);
    assert(audio == 1);
}

static void run(u8 slot)
{
    dip = slot;
    setup();
    update();
    assert(!writes && !disables);
    for (int i = 0; i < 32; i++) {
        setup();
        packet[i] ^= 1;
        update();
        assert(writes == (i != 3 && i != 31));
        assert(!disables && !warnings && control == (0x381 | bit));
    }
    for (int i = 0; i <= 2; i++) {
        setup();
        loss = i;
        start_audio();
        assert(writes == (loss != 0) && !warnings);
        assert(control == (0x381 | bit));
        assert(packet[4] == state.infoframes.drm.data[3]);
    }
    setup();
    stuck = true;
    packet[30] ^= 1;
    update();
    assert(writes == 1 && warnings == 1);
    setup();
    state.infoframes.enable = 0;
    start_audio();
    assert(!reads && !writes);
    update();
    assert(control == 0x381 && disables == 1);
    for (int i = 0; i < 6; i++) {
        setup();
        switch (i) {
        case 0: state.hdmi = false; break;
        case 1: state.has_audio = false; break;
        case 2: state.has_infoframe = false; break;
        case 3: screen.slot = 1; break; /* display version 9 */
        case 4: port.write_infoframe = converter_write; break;
        case 5: state.infoframes.drm.any.type = 0x81; break;
        }
        start_audio();
        assert(!reads && !writes && !warnings);
    }
}

int main(void)
{
    run(INTEL_HDMI_DRM_DIP_DRM);
    run(1);
    puts("PASS: HDMI static metadata on fastset and audio enable");
    return 0;
}
