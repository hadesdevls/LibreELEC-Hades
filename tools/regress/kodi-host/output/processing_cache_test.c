// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 Hades
// Keep facts and pixels together when the bridge revisits a stored view or the last draw fails.
#include <assert.h>
#include <stdbool.h>
#include <stdio.h>
#include <stddef.h>
#include "cache_types.inc"
struct dvbridge_renderer {
    struct dvbridge_picture_info picture_info[2];
    struct { int curve; bool enabled; } hdr10_mapping;
    bool hdr10_whole, upscaled, curve_given, curve_fits;
    int hdr10_shown;
};
struct upscaler { int method; };
#include "cache_get.inc"
static void draw(struct dvbridge_renderer *r, int into, int kept, bool sdr, int method)
{
    struct dvbridge_view view = {0,0,1920,1080,0,0,3840,2160};
    const struct upscaler shader = {method};
    const struct upscaler *up = method ? &shader : NULL;
#include "cache_write.inc"
}
int main(void)
{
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
    draw(&r,1,-1,false,7);
    const struct dvbridge_picture_info *q = dvbridge_render_picture_info(&r);
    assert(q != p && q->hdr && q->mapped && q->hdr10plus && !q->fits && q->curve==2 && !q->upscaler);
    r.curve_given = false;
    draw(&r,0,0,false,7);
    assert(dvbridge_render_picture_info(&r)==p && p->upscaler==3 && !p->hdr && !p->mapped);
    draw(&r,1,1,true,7);
    assert(dvbridge_render_picture_info(&r)==q && q->hdr10plus && q->hdr);
    r.curve_given = r.curve_fits = true;
    draw(&r,0,-1,false,0);
    assert(dvbridge_render_picture_info(&r)->fits);
    r.hdr10_whole = false;
    assert(!dvbridge_render_picture_info(&r));
    puts("ok: no picture, active and failed shader, two cached views, HDR10+ retained, fitting scene, lost texture");
}
