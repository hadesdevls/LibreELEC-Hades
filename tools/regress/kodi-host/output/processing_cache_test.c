// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
// Keep facts and pixels together when the bridge revisits a stored view or the last draw fails.
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stddef.h>
#include <stdlib.h>
#include <math.h>
#include "cache_types.inc"
// Keep the transfer and primaries names distinct. No display, shader or libplacebo required.
enum pl_color_transfer { PL_COLOR_TRC_UNKNOWN, PL_COLOR_TRC_BT_1886, PL_COLOR_TRC_GAMMA18,
                         PL_COLOR_TRC_GAMMA20, PL_COLOR_TRC_GAMMA22, PL_COLOR_TRC_GAMMA26,
                         PL_COLOR_TRC_GAMMA28 };
enum pl_color_primaries { PL_COLOR_PRIM_UNKNOWN, PL_COLOR_PRIM_BT_709, PL_COLOR_PRIM_BT_2020,
                          PL_COLOR_PRIM_DISPLAY_P3 };
static bool dvbridge_hdr10_mapping_valid(const struct dvbridge_hdr10_mapping *m)
{
    (void)m;
    abort(); // No mastering primaries in these samples.
}
#include "sdr_display.inc"
struct dvbridge_renderer {
    struct dvbridge_picture_info picture_info[2], direct_info;
    struct dvbridge_hdr10_mapping hdr10_mapping;
    bool hdr10_whole, upscaled, curve_given, curve_fits, direct_drawn;
    int hdr10_shown;
    bool low_latency, ready, tunnel_frame;
    const void *pending;
    unsigned ll_levels, next_levels;
};
struct upscaler { int method; };
static const void *direct; // the framebuffer of the window, for a picture that is drawn into it at once
#include "cache_get.inc"
#include "cache_levels.inc"
static void draw(struct dvbridge_renderer *r, int into, int kept, bool sdr, int method)
{
    struct dvbridge_view view = {0,0,1920,1080,0,0,3840,2160};
    const struct upscaler shader = {method};
    const struct upscaler *up = method ? &shader : NULL;
    const unsigned levels = r->next_levels;
#include "cache_write.inc"
}
static void target(struct dvbridge_renderer *r, struct dvbridge_hdr10_mapping m,
                   float white, float gamma, enum pl_color_transfer transfer)
{
    const enum dvbridge_hdr10_gamut gamuts[] = {DVBRIDGE_HDR10_GAMUT_BT709,
        DVBRIDGE_HDR10_GAMUT_BT2020, DVBRIDGE_HDR10_GAMUT_P3_D65};
    const enum pl_color_primaries primaries[] = {PL_COLOR_PRIM_BT_709,
        PL_COLOR_PRIM_BT_2020, PL_COLOR_PRIM_DISPLAY_P3};
    assert(dvbridge_sdr_transfer(&m) == transfer);
    for (size_t i = 0; i < sizeof(gamuts) / sizeof(*gamuts); ++i) {
        m.gamut = gamuts[i];
        assert(dvbridge_sdr_primaries(&m) == primaries[i]);
        r->hdr10_mapping = m;
        draw(r, 0, -1, false, 0);
        const struct dvbridge_picture_info *p = dvbridge_render_picture_info(r);
        assert(p && p->hdr && p->mapped);
        assert(p->sdr_white == white);
        assert(p->sdr_gamma == gamma);
    }
}

static void targets(struct dvbridge_renderer *r)
{
    const struct dvbridge_hdr10_mapping projector = dvbridge_sdr_mapping_for(DVBRIDGE_SDR_TARGET_PROJECTOR, NULL);
    const struct dvbridge_hdr10_mapping bright = dvbridge_sdr_mapping_for(DVBRIDGE_SDR_TARGET_BRIGHT_ROOM, NULL);
    target(r, projector, 100, 2.4f, PL_COLOR_TRC_BT_1886);
    target(r, bright, 300, 2.2f, PL_COLOR_TRC_GAMMA22);
    target(r, dvbridge_sdr_mapping_for(DVBRIDGE_SDR_TARGET_REFERENCE, NULL), 203, 2.4f, PL_COLOR_TRC_BT_1886);
    target(r, dvbridge_sdr_mapping_custom(NAN, NAN, NULL), 203, 2.4f, PL_COLOR_TRC_BT_1886);
    target(r, dvbridge_sdr_mapping_custom(5, 1, NULL), 20, 1.8f, PL_COLOR_TRC_GAMMA18);
    target(r, dvbridge_sdr_mapping_custom(1501, 3, NULL), 1500, 2.8f, PL_COLOR_TRC_GAMMA28);
    target(r, dvbridge_sdr_mapping_custom(88, 2.07f, NULL), 88, 2.0f, PL_COLOR_TRC_GAMMA20);
    target(r, dvbridge_sdr_mapping_custom(210, 2.2f, NULL), 210, 2.2f, PL_COLOR_TRC_GAMMA22);
    target(r, dvbridge_sdr_mapping_custom(100, 2.4f, NULL), 100, 2.4f, PL_COLOR_TRC_BT_1886);
    target(r, dvbridge_sdr_mapping_custom(145, 2.6f, NULL), 145, 2.6f, PL_COLOR_TRC_GAMMA26);

    r->hdr10_mapping = projector;
    draw(r, 0, -1, false, 0);
    r->hdr10_mapping = bright;
    draw(r, 1, -1, false, 0);
    r->hdr10_mapping.enabled = false;
    draw(r, 0, 0, false, 0);
    const struct dvbridge_picture_info *p = dvbridge_render_picture_info(r);
    assert(p->sdr_white == 100 && p->sdr_gamma == 2.4f);
    draw(r, 1, 1, false, 0);
    p = dvbridge_render_picture_info(r);
    assert(p->sdr_white == 300 && p->sdr_gamma == 2.2f);
    draw(r, 1, -1, true, 0);
    p = dvbridge_render_picture_info(r);
    assert(!p->mapped && !p->hdr && !p->sdr_white && !p->sdr_gamma);
    r->hdr10_mapping.enabled = true;
    r->hdr10_mapping.target = DVBRIDGE_HDR10_TARGET_HDR10;
    r->hdr10_mapping.peak = 1000;
    r->hdr10_mapping.gamma22 = false;
    draw(r, 0, -1, false, 0);
    p = dvbridge_render_picture_info(r);
    assert(p->mapped && p->hdr && !p->sdr_white && !p->sdr_gamma);
}

static void used_levels(void)
{
    const unsigned l1 = 1u << 1, l2 = 1u << 2, l3 = 1u << 3, l8 = 1u << 8, l10 = 1u << 10;
    struct dvbridge_hdr10_mapping m = {.target = DVBRIDGE_HDR10_TARGET_HDR10};
    struct dvbridge_level1 s = {.level3 = true, .offset = {0, 42, 0}};
    struct trim_pass pass = {.on = true, .trim = {.level = 2, .gain = 1.125f, .power = 1.0f}};
    assert(mapped_levels(NULL, &m, &pass) == 0); // No hook call.
    assert(mapped_levels(&s, &m, &pass) == l1); // Rejected offsets.
    pass.called = true;
    assert(mapped_levels(&s, &m, &pass) == (l1 | l2));
    pass.trim.level = 8;
    s.applied = true;
    assert(mapped_levels(&s, &m, &pass) == (l1 | l3 | l8));
    pass.trim.target_l10 = true;
    assert(mapped_levels(NULL, &m, &pass) == (l8 | l10));
    pass.trim.gain = 1.0f;
    assert(mapped_levels(NULL, &m, &pass) == 0); // Identity, even with a known target.
    pass.trim.chroma = 0.125f;
    assert(mapped_levels(NULL, &m, &pass) == 0);
    pass.v.b[3] = DVBRIDGE_TRIM_COLOR_B3;
    assert(mapped_levels(NULL, &m, &pass) == 0); // No saturation gain in B.3.
    pass.trim.saturation = 0.125f;
    assert(mapped_levels(NULL, &m, &pass) == (l8 | l10));
    pass.v.b[3] = DVBRIDGE_TRIM_COLOR_NONE;
    assert(mapped_levels(NULL, &m, &pass) == 0); // HDR10 omits both color controls.
    pass.v.b[3] = DVBRIDGE_TRIM_COLOR_IPT;
    pass.trim.saturation = 0.0f;
    assert(mapped_levels(NULL, &m, &pass) == (l8 | l10));
    pass.on = false;
    s.offset[1] = 0;
    s.offset[0] = 42;
    s.min = 0.02f;
    s.clip = 0.03f;
    assert(mapped_levels(&s, &m, &pass) == (l1 | l8)); // Retry with only a clip from a preset.
    s.clip_l10 = true;
    assert(mapped_levels(&s, &m, &pass) == (l1 | l8 | l10));
    m.target = DVBRIDGE_HDR10_TARGET_SDR;
    m.curve = DVBRIDGE_HDR10_CURVE_BT2390;
    assert(mapped_levels(&s, &m, &pass) == (l1 | l3 | l8 | l10));
    struct dvbridge_renderer r = {.ready = true, .low_latency = true, .pending = &s, .ll_levels = l8};
    assert(dvbridge_render_ll_levels(&r) == l8);
    r.ready = false;
    assert(!dvbridge_render_ll_levels(&r));
    r.ready = true;
    r.pending = NULL;
    assert(!dvbridge_render_ll_levels(&r));
    r.pending = &s;
    r.low_latency = false;
    assert(!dvbridge_render_ll_levels(&r));
    r.low_latency = r.tunnel_frame = true;
    assert(!dvbridge_render_ll_levels(&r));
}

int main(void)
{
    used_levels();
    struct dvbridge_renderer r = {0};
    assert(!dvbridge_render_picture_info(NULL));
    assert(!dvbridge_render_picture_info(&r));
    r.upscaled = true;
    draw(&r,0,-1,true,3);
    const struct dvbridge_picture_info *p = dvbridge_render_picture_info(&r);
    assert(p && p->upscaler == 3 && !p->hdr && !p->mapped && p->view.dst_width == 3840);
    r.hdr10_mapping.enabled = r.curve_given = true;
    r.hdr10_mapping.curve = 2;
    r.upscaled = false;
    r.next_levels = 1u << 8;
    draw(&r,1,-1,false,7);
    const struct dvbridge_picture_info *q = dvbridge_render_picture_info(&r);
    assert(q != p && q->hdr && q->mapped && q->hdr10plus && !q->fits && q->curve==2 && !q->upscaler);
    r.curve_given = false;
    r.next_levels = 1u << 2;
    draw(&r,0,0,false,7);
    assert(dvbridge_render_picture_info(&r)==p && p->upscaler==3 && !p->hdr && !p->mapped);
    assert(p->mapped_levels == 0);
    draw(&r,1,1,true,7);
    assert(dvbridge_render_picture_info(&r)==q && q->hdr10plus && q->hdr);
    assert(q->mapped_levels == (1u << 8));
    r.curve_given = r.curve_fits = true;
    draw(&r,0,-1,false,0);
    assert(dvbridge_render_picture_info(&r)->fits);
    assert(dvbridge_render_picture_info(&r)->mapped_levels == (1u << 2));
    r.hdr10_whole = false;
    assert(!dvbridge_render_picture_info(&r));
    // (3.0) drawn at once: its own facts, those of the textures as they were, and none of them the last picture
    const struct dvbridge_picture_info kept[2] = {r.picture_info[0], r.picture_info[1]};
    r.hdr10_mapping.enabled = r.curve_given = false;
    r.upscaled = true;
    direct = &r;
    r.next_levels = 0;
    draw(&r,0,-1,true,5);
    direct = NULL;
    p = dvbridge_render_picture_info(&r);
    assert(p && p != &r.picture_info[0] && p != &r.picture_info[1] && p->upscaler==5 && !p->hdr && !p->mapped);
    assert(r.picture_info[0].hdr==kept[0].hdr && r.picture_info[0].fits==kept[0].fits && !r.hdr10_whole);
    assert(!p->mapped_levels && r.picture_info[0].mapped_levels == (1u << 2));
    draw(&r,1,1,true,7);
    p = dvbridge_render_picture_info(&r);
    assert(p==&r.picture_info[1] && p->hdr10plus==kept[1].hdr10plus);
    assert(p->mapped_levels == (1u << 8));
    r.upscaled = false;
    targets(&r);
    puts("ok: mapped Dolby Vision levels, mapped SDR whites, transfers and gamuts, no picture, active and failed shader, two cached views, HDR10+ retained, fitting scene, lost texture, drawn at once");
}
