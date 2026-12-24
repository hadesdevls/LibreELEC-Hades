// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
/* ipt_test.c: what a picture in IPT-PQ-c2 (the base layer of profiles 5, 10.0 and 20.0) is composed with while its own
 * metadata (RPU) are missing (dvbridge_measured.c):
 *   without    those of the last picture that had them, without the blocks that say something of its scene, the others as
 *              they were; the ones given are not written to, and ones that cannot be read give nothing;
 *   neutral    where none ever came: the matrices that every RPU of such a stream has, no curve, and in narrow range the
 *              one that takes the codes of BT.2100 to the full range, whose numbers are those of the RPU of an MV-HEVC
 *              film as Apple codes it (assets/tests/profile20_apple.bin of dovi_tool 2.3.1, read with that tool's own
 *              reader: they are written here); the range of the mastering display, or 4000 cd/m2 without one.
 * prints "ok:" and "FAIL:" lines, then IPT: <n> checks, <n> failed */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <libavutil/mem.h>

#include "dvbridge_hdr10plus.h"
#include "dvbridge_measured.h"

static int g_checks, g_failed;
static void Check(int ok, const char *what)
{
    ++g_checks;
    g_failed += !ok;
    printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
}

static double Pq(double nits)
{
    const double y = pow(nits / 10000.0, 2610.0 / 16384);
    return pow((3424.0 / 4096 + 2413.0 / 128 * y) / (1 + 2392.0 / 128 * y), 2523.0 / 32);
}

/* a code of 10 bits as the composer takes it, through the curve of a component: 0 to 1 */
static double Mapped(const AVDOVIMetadata *m, int c, int code)
{
    const AVDOVIReshapingCurve *v = &av_dovi_get_mapping(m)->curves[c];
    const double one = (double)(1 << av_dovi_get_header(m)->coef_log2_denom);
    return (v->poly_coef[0][0] / one + v->poly_coef[0][1] / one * code / 1024.0) * 4096 / 4095;
}

static int Is(AVRational a, int num, int den) { return a.den && (int64_t)a.num * den == (int64_t)num * a.den; }

static void Neutral(const AVMasteringDisplayMetadata *mastering, bool narrow, double nits, const char *of)
{
    char text[200];
    size_t size = 0;
    AVDOVIMetadata *m = dvbridge_ipt_placeholder(mastering, NULL, narrow, &size);
    snprintf(text, sizeof(text), "%s: made", of);
    Check(m && size >= sizeof(*m), text);
    if (!m)
        return;
    const AVDOVIRpuDataHeader *h = av_dovi_get_header(m);
    const AVDOVIColorMetadata *c = av_dovi_get_color(m);
    static const int ycc[9] = {8192, 799, 1681, 8192, -933, 1091, 8192, 267, -5545};
    static const int lms[9] = {17081, -349, -349, -349, 17081, -349, -349, -349, 17081};
    int same = h->vdr_rpu_profile == 0 && h->bl_video_full_range_flag == 1 && h->disable_residual_flag == 1 &&
               h->bl_bit_depth == 10 && c->signal_eotf == 65535 && c->signal_color_space == 2 &&
               Is(c->ycc_to_rgb_offset[0], 0, 1) && Is(c->ycc_to_rgb_offset[1], 1, 2) && Is(c->ycc_to_rgb_offset[2], 1, 2);
    for (int i = 0; i < 9; ++i)
        same = same && Is(c->ycc_to_rgb_matrix[i], ycc[i], 8192) && Is(c->rgb_to_lms_matrix[i], lms[i], 16384);
    snprintf(text, sizeof(text), "%s: the header, the matrices and the offsets of an RPU of IPT-PQ-c2", of);
    Check(same, text);
    snprintf(text, sizeof(text), "%s: nothing said of a scene, up to %.0f cd/m2 (code %d)", of, nits, c->source_max_pq);
    Check(m->num_ext_blocks == 1 && av_dovi_get_ext(m, 0)->level != 1 ? 1 : m->num_ext_blocks == 0, text);
    snprintf(text, sizeof(text), "%s: the brightest of its source is code %d", of, (int)(Pq(nits) * 4095 + 0.5));
    Check(c->source_max_pq == (int)(Pq(nits) * 4095 + 0.5) && !c->scene_refresh_flag, text);
    const AVDOVIDataMapping *map = av_dovi_get_mapping(m);
    if (narrow) {
        Check(map->curves[0].poly_coef[0][0] == -612867 && map->curves[0].poly_coef[0][1] == 9803467 &&
                  map->curves[1].poly_coef[0][0] == -599187 && map->curves[1].poly_coef[0][1] == 9584640 &&
                  map->curves[2].poly_coef[0][0] == -599187 && map->curves[2].poly_coef[0][1] == 9584640,
              "narrow: the very numbers of Apple's RPU");
        Check(fabs(Mapped(m, 0, 64)) < 1e-3 && fabs(Mapped(m, 0, 940) - 1) < 1e-3 && fabs(Mapped(m, 1, 64)) < 1e-3 &&
                  fabs(Mapped(m, 2, 512) - 0.5) < 1e-3 && fabs(Mapped(m, 1, 960) - 1) < 1e-3,
              "narrow: black, white, no colour and the ends of the colours where BT.2100 has them");
    } else {
        int plain = 1;
        for (int i = 0; i < 3; ++i)
            plain = plain && map->curves[i].poly_coef[0][0] == 0 && map->curves[i].poly_coef[0][1] == 1 << 23;
        snprintf(text, sizeof(text), "%s: the codes as they are", of);
        Check(plain, text);
    }
    av_free(m);
}

int main(void)
{
    size_t size = 0;
    AVDOVIMetadata *m = av_dovi_metadata_alloc(&size);
    static const int levels[] = {1, 2, 2, 4, 6, 3, 5, 9, 8, 8, 10, 11, 254, 1};
    static const int stay[] = {6, 9, 11, 254};
    const int n = sizeof(levels) / sizeof(levels[0]);
    AVDOVIColorMetadata *c = av_dovi_get_color(m);
    c->scene_refresh_flag = 1;
    c->source_max_pq = 3079;
    av_dovi_get_mapping(m)->curves[1].poly_coef[0][1] = 12345;
    m->num_ext_blocks = n;
    for (int i = 0; i < n; ++i) {
        AVDOVIDmData *e = av_dovi_get_ext(m, i);
        memset(e, 0, m->ext_block_size);
        e->level = (uint8_t)levels[i];
        if (levels[i] == 6)
            e->l6.max_luminance = 4000;
        if (levels[i] == 254)
            e->l254.dm_version_index = 2;
        if (levels[i] == 11)
            e->l11.content_type = 1;
    }
    AVDOVIMetadata *before = av_memdup(m, size), *w = dvbridge_without_scene(m, size);
    int ok = w && w->num_ext_blocks == 4;
    for (int i = 0; ok && i < 4; ++i)
        ok = av_dovi_get_ext(w, i)->level == stay[i];
    Check(ok, "without: the blocks of levels 6, 9, 11 and 254 stay, in their order; 1 to 5, 8 and 10 go, each of them");
    Check(ok && av_dovi_get_ext(w, 0)->l6.max_luminance == 4000 && av_dovi_get_ext(w, 2)->l11.content_type == 1 &&
              av_dovi_get_ext(w, 3)->l254.dm_version_index == 2, "without: those that stay say what they said");
    Check(w && !av_dovi_get_color(w)->scene_refresh_flag && av_dovi_get_color(w)->source_max_pq == 3079 &&
              av_dovi_get_mapping(w)->curves[1].poly_coef[0][1] == 12345, "without: the curves and the source stay; no scene begins");
    Check(before && !memcmp(before, m, size), "without: the metadata given are not written to");
    av_free(w);
    Check(!dvbridge_without_scene(NULL, size) && !dvbridge_without_scene(m, sizeof(*m) - 1), "without: none, or cut short: nothing");
    m->num_ext_blocks = AV_DOVI_MAX_EXT_BLOCKS + 1;
    Check(!dvbridge_without_scene(m, size), "without: more blocks than there is room for: nothing");
    m->num_ext_blocks = n;
    Check(!dvbridge_without_scene(m, m->ext_block_offset + m->ext_block_size * 3), "without: blocks past the end: nothing");
    av_free(before);
    av_free(m);

    AVMasteringDisplayMetadata display = {0};
    display.has_luminance = 1;
    display.max_luminance = (AVRational){1000, 1};
    display.min_luminance = (AVRational){1, 10000};
    Neutral(&display, true, 1000, "narrow, a display of 1000 cd/m2");
    Neutral(&display, false, 1000, "full, a display of 1000 cd/m2");
    Neutral(NULL, true, 4000, "narrow, no display known");
    display.max_luminance = (AVRational){0, 1};
    Neutral(&display, false, 4000, "full, a display that makes no sense");
    Check(!dvbridge_ipt_placeholder(NULL, NULL, false, NULL), "nowhere to give its size: nothing");
    printf("IPT: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}
