// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
/* hdr10plus_l1_test.c: the brightest of the level 1 block that HDR10+ sent as Dolby Vision makes from a picture's
 * HDR10+ statistics (dvbridge_hdr10plus_level1()). ST 2094-40 B.3 takes the brightest as the highest MaxSCL, or,
 * where every MaxSCL is 0 (an encoder that does not write it), the last percentile of maxRGB; the level 1 maximum is
 * PQ of it, never below that last percentile. A picture with light and no brightest makes no block (it is measured
 * from the picture); a picture whose statistics are all 0 is black, and its block is that of a black picture.
 * The statistics are those of FFmpeg's FATE test hevc-hdr10-plus-metadata (as in hdr10plus_test.cpp), with MaxSCL
 * changed per case:
 *   given         MaxSCL as given: the maximum is PQ of the highest (0.0334)
 *   one 0         one MaxSCL 0: the same
 *   all 0         every MaxSCL 0: the maximum is PQ of the last percentile (0.0294), not the floor of 2081 (100 cd/m2),
 *                 and the block is the one made with each MaxSCL at that percentile
 *   below         every MaxSCL below the last percentile: the maximum is PQ of the last percentile
 *   no brightest  every MaxSCL and every percentile 0, the average above 0: no block
 *   black         every statistic 0: the block of a black picture (2081 and 819)
 * Also check consecutive generated frames, including static metadata replacements and gaps in the
 * statistics, with the same decoder entry point used for playback.
 * usage: hdr10plus_l1_test      prints "ok:" and "FAIL:" lines, then "<n> checks, <f> failed" */
#include <libavutil/mem.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "dvbridge_hdr10plus.h"

static int checks, failed;

static void check(int ok, const char *c, const char *what, unsigned got, unsigned want)
{
    ++checks;
    if (ok)
        printf("ok:   %s: %s (%u)\n", c, what, got);
    else {
        ++failed;
        printf("FAIL: %s: %s: %u, not %u\n", c, what, got, want);
    }
}

/* a 12-bit PQ code of light in [0, 1] of 10000 cd/m2 (SMPTE ST 2084) */
static unsigned pq12(double y)
{
    const double m1 = 2610.0 / 16384, m2 = 2523.0 / 4096 * 128;
    const double c1 = 3424.0 / 4096, c2 = 2413.0 / 4096 * 32, c3 = 2392.0 / 4096 * 32;
    const double p = pow(y, m1);
    return (unsigned)floor(pow((c1 + c2 * p) / (1 + c3 * p), m2) * 4095 + 0.5);
}

static void fate(AVDynamicHDRPlus *m, int s0, int s1, int s2)
{
    static const int percentages[9] = {1, 5, 10, 25, 50, 75, 90, 95, 99};
    static const int percentiles[9] = {30, 2940, 255, 70, 1340, 1600, 1850, 1950, 2940};
    memset(m, 0, sizeof(*m));
    m->itu_t_t35_country_code = 0xB5;
    m->application_version = 1;
    m->num_windows = 1;
    m->targeted_system_display_maximum_luminance = (AVRational){400, 1};
    AVHDRPlusColorTransformParams *w = &m->params[0];
    w->maxscl[0] = (AVRational){s0, 100000};
    w->maxscl[1] = (AVRational){s1, 100000};
    w->maxscl[2] = (AVRational){s2, 100000};
    w->average_maxrgb = (AVRational){510, 100000};
    w->num_distribution_maxrgb_percentiles = 9;
    for (int i = 0; i < 9; ++i) {
        w->distribution_maxrgb[i].percentage = percentages[i];
        w->distribution_maxrgb[i].percentile = (AVRational){percentiles[i], 100000};
    }
    w->fraction_bright_pixels = (AVRational){1, 1000};
}

/* A stream can replace static metadata at a sequence boundary without changing its HDR10+ statistics.
 * Compare the actual metadata of each picture, not just the decoder's classification. */
static void scene_cache(void)
{
    struct dvbridge_hdr10plus_scene *s = dvbridge_hdr10plus_scene_create();
    if (!s) {
        check(0, "scene", "allocation", 0, 1);
        return;
    }
    AVDynamicHDRPlus a;
    fate(&a, 3340, 2870, 2720);
    AVMasteringDisplayMetadata display = {.has_luminance = 1, .min_luminance = {1, 10000}, .max_luminance = {1000, 1}};
    AVContentLightMetadata light = {.MaxCLL = 800, .MaxFALL = 300};
    size_t bytes = 0;
    bool repeated = false;
    unsigned of = 0;
    const AVDOVIMetadata *m = dvbridge_hdr10plus_next_of(s, &a, &display, &light, &bytes, &repeated, &of);
    if (!m || m->num_ext_blocks != 3) {
        check(0, "scene", "initial metadata", 0, 1);
        dvbridge_hdr10plus_scene_destroy(s);
        return;
    }
    const unsigned cut = DVBRIDGE_HDR10PLUS_OWN | DVBRIDGE_HDR10PLUS_CUT;
    check(of == cut && !repeated &&
              av_dovi_get_color(m)->scene_refresh_flag, "scene", "one initial refresh", of, cut);
    const unsigned l1 = av_dovi_get_ext(m, 0)->l1.max_pq;
    display.max_luminance = (AVRational){10000000, 10000};
    m = dvbridge_hdr10plus_next_of(s, &a, &display, &light, &bytes, &repeated, &of);
    check(m && of == DVBRIDGE_HDR10PLUS_OWN && !repeated && !av_dovi_get_color(m)->scene_refresh_flag,
          "scene", "equivalent fractions continue", of, DVBRIDGE_HDR10PLUS_OWN);
    const AVDOVIMetadata *cached = m;
    display.max_luminance = (AVRational){4000, 1};
    m = dvbridge_hdr10plus_next_of(s, &a, &display, &light, &bytes, &repeated, &of);
    check(m && av_dovi_get_color(m)->source_max_pq == pq12(0.4) &&
              av_dovi_get_ext(m, 2)->l6.max_luminance == 4000, "scene", "new mastering white",
          m ? av_dovi_get_color(m)->source_max_pq : 0, pq12(0.4));
    display.min_luminance.num = 50;
    m = dvbridge_hdr10plus_next_of(s, &a, &display, &light, &bytes, &repeated, &of);
    check(m && av_dovi_get_color(m)->source_min_pq == pq12(0.005 / 10000) &&
              av_dovi_get_ext(m, 2)->l6.min_luminance == 50, "scene", "new mastering black",
          m ? av_dovi_get_color(m)->source_min_pq : 0, pq12(0.005 / 10000));
    light.MaxCLL = 2000;
    m = dvbridge_hdr10plus_next_of(s, &a, &display, &light, &bytes, &repeated, &of);
    check(m && av_dovi_get_ext(m, 2)->l6.max_cll == 2000, "scene", "new MaxCLL",
          m ? av_dovi_get_ext(m, 2)->l6.max_cll : 0, 2000);
    light.MaxFALL = 500;
    m = dvbridge_hdr10plus_next_of(s, &a, &display, &light, &bytes, &repeated, &of);
    check(m && av_dovi_get_ext(m, 2)->l6.max_fall == 500, "scene", "new MaxFALL",
          m ? av_dovi_get_ext(m, 2)->l6.max_fall : 0, 500);
    check(m && !repeated && of == DVBRIDGE_HDR10PLUS_OWN && !av_dovi_get_color(m)->scene_refresh_flag &&
              av_dovi_get_ext(m, 0)->l1.max_pq == l1, "scene", "same level 1 without another cut", of,
          DVBRIDGE_HDR10PLUS_OWN);

    check(m && m == cached, "scene", "reuse the same allocation", m == cached, 1);
    display.max_luminance.den = 0;
    m = dvbridge_hdr10plus_next_of(s, &a, &display, &light, &bytes, &repeated, &of);
    check(m && repeated && of == DVBRIDGE_HDR10PLUS_INCOMPLETE &&
              av_dovi_get_color(m)->source_max_pq == pq12(0.4), "scene", "invalid mastering cannot replace a source",
          m ? av_dovi_get_color(m)->source_max_pq : 0, pq12(0.4));
    display.max_luminance.den = 1;
    display.max_luminance.num = 2000;
    m = dvbridge_hdr10plus_next_of(s, NULL, &display, &light, &bytes, &repeated, &of);
    check(m && repeated && of == DVBRIDGE_HDR10PLUS_NONE && av_dovi_get_color(m)->source_max_pq == pq12(0.2),
          "gap", "new source range even without HDR10+", m ? av_dovi_get_color(m)->source_max_pq : 0, pq12(0.2));
    m = dvbridge_hdr10plus_next_of(s, &a, NULL, NULL, &bytes, &repeated, &of);
    check(m && repeated && of == DVBRIDGE_HDR10PLUS_INCOMPLETE && av_dovi_get_color(m)->source_max_pq == pq12(0.2),
          "gap", "absent mastering keeps the last range", m ? av_dovi_get_color(m)->source_max_pq : 0, pq12(0.2));
    a.application_version = 0; /* Entries 5 and 10 now describe a decreasing distribution. */
    display.max_luminance.num = 1000;
    m = dvbridge_hdr10plus_next_of(s, &a, &display, &light, &bytes, &repeated, &of);
    check(m && repeated && of == (DVBRIDGE_HDR10PLUS_INCOMPLETE | DVBRIDGE_HDR10PLUS_CUT),
          "version", "invalid distribution starts an incomplete scene", of,
          DVBRIDGE_HDR10PLUS_INCOMPLETE | DVBRIDGE_HDR10PLUS_CUT);
    check(m && av_dovi_get_color(m)->source_max_pq == pq12(0.1),
          "version", "incomplete scene uses current range", m ? av_dovi_get_color(m)->source_max_pq : 0, pq12(0.1));
    a.application_version = 1;
    m = dvbridge_hdr10plus_next_of(s, &a, &display, &light, &bytes, &repeated, &of);
    check(m && !repeated && of == DVBRIDGE_HDR10PLUS_OWN && av_dovi_get_ext(m, 0)->l1.max_pq == l1,
          "scene", "statistics return", of, DVBRIDGE_HDR10PLUS_OWN);
    a.params[0].maxscl[1].num = 0;
    m = dvbridge_hdr10plus_next_of(s, &a, &display, &light, &bytes, &repeated, &of);
    check(m && !repeated && of == (DVBRIDGE_HDR10PLUS_OWN | DVBRIDGE_HDR10PLUS_CUT),
          "scene", "changed statistics refresh once", of, DVBRIDGE_HDR10PLUS_OWN | DVBRIDGE_HDR10PLUS_CUT);
    a.params[0].maxscl[1].den = 0;
    m = dvbridge_hdr10plus_next_of(s, &a, &display, &light, &bytes, &repeated, &of);
    check(m && repeated && of == (DVBRIDGE_HDR10PLUS_INCOMPLETE | DVBRIDGE_HDR10PLUS_CUT),
          "scene", "invalid fraction is not zero", of, DVBRIDGE_HDR10PLUS_INCOMPLETE | DVBRIDGE_HDR10PLUS_CUT);
    dvbridge_hdr10plus_scene_reset(s);
    m = dvbridge_hdr10plus_next_of(s, NULL, &display, &light, &bytes, &repeated, &of);
    check(!m && !repeated && of == DVBRIDGE_HDR10PLUS_NONE, "seek", "no frame retained", of,
          DVBRIDGE_HDR10PLUS_NONE);
    display.min_luminance = (AVRational){7, 1};
    size_t len = 0;
    AVDOVIMetadata *wide = dvbridge_profile81_metadata(0, 3079, 819, NULL, &display, NULL, false, &len);
    const AVDOVIDmData *level = wide ? av_dovi_find_level(wide, 6) : NULL;
    check(level && level->l6.min_luminance == UINT16_MAX &&
              av_dovi_get_color(wide)->source_min_pq == pq12(7.0 / 10000),
          "source", "black level fits level 6 without changing PQ", level ? level->l6.min_luminance : 0, UINT16_MAX);
    av_free(wide);
    dvbridge_hdr10plus_scene_destroy(s);
}

int main(void)
{
    scene_cache();
    AVDynamicHDRPlus m;
    struct dvbridge_hdr10plus_l1 l1, ref;
    const unsigned top = pq12(0.0334), last = pq12(0.0294);

    fate(&m, 3340, 2870, 2720);
    int made = dvbridge_hdr10plus_level1(&m, &l1);
    check(made, "given", "a block is made", (unsigned)made, 1);
    check(l1.max_measured == top, "given", "the maximum is PQ of the highest MaxSCL", l1.max_measured, top);
    check(l1.max_pq == top, "given", "and is sent so", l1.max_pq, top);

    fate(&m, 3340, 2870, 0);
    made = dvbridge_hdr10plus_level1(&m, &l1);
    check(made && l1.max_measured == top, "one 0", "the maximum is PQ of the highest MaxSCL", l1.max_measured, top);

    fate(&m, 2940, 2940, 2940);
    dvbridge_hdr10plus_level1(&m, &ref);
    fate(&m, 0, 0, 0);
    made = dvbridge_hdr10plus_level1(&m, &l1);
    check(made, "all 0", "a block is made", (unsigned)made, 1);
    check(l1.max_measured == last, "all 0", "the maximum is PQ of the last percentile", l1.max_measured, last);
    check(l1.max_pq == last && last > 2081, "all 0", "and is sent so, above the floor of 100 cd/m2", l1.max_pq, last);
    check(l1.avg_measured == ref.avg_measured && l1.avg_pq == ref.avg_pq && l1.knots == ref.knots, "all 0",
          "the average is that of the block with each MaxSCL at the last percentile", l1.avg_measured,
          ref.avg_measured);

    fate(&m, 1000, 1000, 1000);
    made = dvbridge_hdr10plus_level1(&m, &l1);
    check(made && l1.max_measured == last, "below", "the maximum is never below the last percentile",
          l1.max_measured, last);

    fate(&m, 0, 0, 0);
    for (int i = 0; i < 9; ++i)
        m.params[0].distribution_maxrgb[i].percentile = (AVRational){0, 100000};
    made = dvbridge_hdr10plus_level1(&m, &l1);
    check(!made, "no brightest", "no block is made", (unsigned)made, 0);

    m.params[0].average_maxrgb = (AVRational){0, 100000};
    made = dvbridge_hdr10plus_level1(&m, &l1);
    check(made, "black", "a block is made", (unsigned)made, 1);
    check(l1.max_measured == 0 && l1.avg_measured == 0, "black", "its maximum and average measured are 0",
          l1.max_measured + l1.avg_measured, 0);
    check(l1.min_pq == 0 && l1.max_pq == 2081 && l1.avg_pq == 819, "black", "it is sent as a black picture measured",
          l1.max_pq, 2081);

    printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
