// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
/* scenes_test.c: HDR10 mapped by its own scene (dvbridge_scene_map.h of the Kodi tree), over the per-picture
 * measurements of a stream (the input of hades_dump.c: "A ..." then one "F ..." line a picture: its index, pts, the
 * scene refresh of its RPU and that RPU's level 1, the minimum, average and maximum of maxRGB that Hades measures, its
 * active area and its 16x9 grid of mean maxRGB, PQ codes of 4095). The pictures go through dvbridge_measured as Kodi
 * gives them (each one measured <ahead> pictures before it is presented; -1: a picture late) and the mapping is
 * decided by dvbridge_scene_map_next(), with the static metadata of a mastering display of <peak> cd/m2. Checked on
 * every picture:
 *   bound     the brightest mapped from is never above the mastering peak;
 *   peak      a scene held at the mastering peak is mapped from the peak itself (as the static metadata map), not
 *             from the 12-bit code under it, and any other from its code exactly;
 *   fall      within a scene it never falls;
 *   ahead     where the picture was measured in time, the brightest of its scene up to each of the pictures measured
 *             after it (as many as dvbridge_measured tells) is the one this test reckons from the pictures since the
 *             scene began;
 *   rise      where the picture was measured in time, within a scene the brightest mapped from is the brightest of
 *             the scene up to that picture, or above it the step toward a light measured ahead that this test
 *             reckons apart: for a light k pictures after the next one, (light - before) / (k + 2) rounded up, the
 *             largest of those; never all of a light before it is there, never short of the one that came;
 *   clip      where the picture was measured in time, its own brightest (up to the mastering peak) is never above
 *             what it is mapped from: no light is brought to the display's peak;
 *   average   the average of the scene (which a dynamic target reads) is that of the first picture of the scene,
 *             held within it and below its brightest; where dvbridge_measured tells, on that first picture, a cut
 *             among the pictures measured after it, the average of the scene before is kept instead;
 *   cut ahead where the picture was measured in time, a cut is told among the pictures measured after it exactly
 *             where they are not all told as of its scene: told, fewer of them are than were measured; not told, as
 *             many are as have content in the scene up to them (a cut told is one as the pictures known then show
 *             it: the one after it, measured later, can tell a flash instead; printed: how many of those told are
 *             followed by a picture that starts a scene when its own turn comes);
 *   nearer    with BT.2390 as the bridge sets it (knee offset 0.5), on displays of 100, 203 and 600 cd/m2, the
 *             picture is mapped at least as near to the master as by the static metadata: the mean |PQ out - PQ in|
 *             over the cells of its grid that the display can show (Delta E ITP on neutral values: 720 times it)
 *             is not above that of the static metadata (by more than 0.0005 Delta E ITP).
 * Printed for the report: on each display, the changes of the curve within a shot (from one picture to the next, the
 * mean |PQ out| over the cells of the grid of the picture, as Delta E ITP) above 0.5 and 1.
 * usage: scenes_test <series> <ahead> <mastering peak>      prints "ok:" and "FAIL:" lines, then SCENES-DONE */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libplacebo/colorspace.h>
#include <libplacebo/shaders/colorspace.h>
#include <libplacebo/tone_mapping.h>

#include "dvbridge_measured.h"
#include "dvbridge_scene_map.h"

#define MAXF 20000
#define NG DVBRIDGE_MEASURED_GRID

struct frame {
    int refresh, rpu[3];
    double min, avg, max;
    float grid[NG];
    int active[4];
};
static struct frame g_f[MAXF];
static int g_n, g_bw, g_bh;
/* per picture: a scene refresh, a cut told ahead, measured in time */
static unsigned char g_refresh[MAXF], g_cut_ahead[MAXF], g_in_time[MAXF];

static unsigned code(double v)
{
    const double c = floor(v * 4095 + 0.5);
    return c < 0 ? 0 : c > 4095 ? 4095 : (unsigned)c;
}

/* SMPTE ST 2084, the inverse of its EOTF: cd/m2 to PQ, in double precision */
static double pq_of(double nits)
{
    const double m1 = 2610.0 / 16384, m2 = 2523.0 / 4096 * 128;
    const double c1 = 3424.0 / 4096, c2 = 2413.0 / 4096 * 32, c3 = 2392.0 / 4096 * 32;
    const double y = pow(nits / 10000.0, m1);
    return pow((c1 + c2 * y) / (1 + c3 * y), m2);
}

static float signal_black(float min)
{
    return min <= pl_hdr_rescale(PL_HDR_NITS, PL_HDR_PQ, PL_COLOR_HDR_BLACK) ? 0.0f : min;
}

struct mapping {
    bool noop;
    struct pl_tone_map_params tone;
    float out_max;
};

/* the tone mapping that pl_shader_color_map_ex() sets up for the bridge's mapping of a PQ picture to a PQ display of
 * peak cd/m2 (dvbridge_display_mapping(): BT.2390 with knee offset 0.5, metadata ANY): from the static metadata
 * (scene 0) or from the brightest of a scene (PQ), with the average map_scene() gives it */
static void mapping_of(float stat_peak, float scene, float peak, struct mapping *m)
{
    struct pl_color_space src = {.primaries = PL_COLOR_PRIM_BT_2020, .transfer = PL_COLOR_TRC_PQ};
    src.hdr.min_luma = PL_COLOR_HDR_BLACK;
    src.hdr.max_luma = stat_peak;
    if (scene > 0) {
        src.hdr.max_pq_y = scene;
        src.hdr.avg_pq_y = pl_color_map_default_params.tone_constants.knee_default * src.hdr.max_pq_y;
    }
    struct pl_color_space dst = {.primaries = PL_COLOR_PRIM_BT_2020, .transfer = PL_COLOR_TRC_PQ};
    dst.hdr.min_luma = PL_COLOR_HDR_BLACK;
    dst.hdr.max_luma = peak;
    struct pl_tone_map_params t = {
        .function = &pl_tone_map_bt2390,
        .constants = {PL_TONE_MAP_CONSTANTS},
        .input_scaling = PL_HDR_PQ,
        .output_scaling = PL_HDR_PQ,
        .lut_size = 256,
        .hdr = src.hdr,
    };
    t.constants.knee_offset = 0.5f; /* DVBRIDGE_BT2390_KNEE_OFFSET */
    pl_color_space_nominal_luma_ex(pl_nominal_luma_params(.color = &src, .metadata = PL_HDR_METADATA_ANY,
                                                          .scaling = PL_HDR_PQ, .out_min = &t.input_min,
                                                          .out_max = &t.input_max, .out_avg = &t.input_avg));
    pl_color_space_nominal_luma_ex(pl_nominal_luma_params(.color = &dst, .metadata = PL_HDR_METADATA_HDR10,
                                                          .scaling = PL_HDR_PQ, .out_min = &t.output_min,
                                                          .out_max = &t.output_max));
    pl_tone_map_params_infer(&t);
    if (fabsf(t.input_max - t.output_max) < 1e-6f)
        t.output_max = t.input_max;
    if (fabsf(t.input_min - t.output_min) < 1e-6f)
        t.output_min = t.input_min;
    t.input_min = signal_black(t.input_min);
    t.output_min = signal_black(t.output_min);
    t.input_max = fmaxf(t.input_max, t.output_max);
    m->tone = t;
    m->noop = pl_tone_map_params_noop(&t);
    m->out_max = t.output_max;
}

static float map(const struct mapping *m, float x)
{
    return m->noop ? fminf(x, m->out_max) : pl_tone_map_sample(x, &m->tone);
}

/* the mean |PQ out - PQ in| over the cells a display of peak_pq can show, as Delta E ITP; -1: none */
static double off_master(const struct mapping *m, const struct frame *f, float peak_pq)
{
    double e = 0;
    unsigned n = 0;
    for (int c = 0; c < NG; ++c) {
        const float x = f->grid[c] / 4095;
        if (x <= peak_pq) {
            e += 720.0 * fabs(map(m, x) - x);
            ++n;
        }
    }
    return n ? e / n : -1;
}

/* the mean change of the picture's cells from one mapping to another, as Delta E ITP */
static double change(const struct mapping *a, const struct mapping *b, const struct frame *f)
{
    double e = 0;
    for (int c = 0; c < NG; ++c) {
        const float x = f->grid[c] / 4095;
        e += 720.0 * fabs(map(a, x) - map(b, x));
    }
    return e / NG;
}

struct count {
    unsigned n;
    int first;
};
static void note(struct count *c, int i)
{
    if (!c->n++)
        c->first = i;
}
static int failed;
static void say(const char *what, const struct count *c, const char *ok)
{
    if (c->n) {
        printf("FAIL: %s: %u pictures (the first: %d)\n", what, c->n, c->first);
        ++failed;
    } else
        printf("ok:   %s\n", ok);
}

/* the brightest of a picture as dvbridge_measured counts it into a scene (codes; 0: no content) */
static unsigned own_of(const struct frame *f)
{
    if (f->active[0] < 0)
        return 0;
    const unsigned c = code(f->max / 4095);
    return c < 2081 ? 2081 : c;
}

int main(int argc, char **argv)
{
    if (argc < 4)
        return 2;
    const int ahead = atoi(argv[2]);
    const float stat_peak = (float)atof(argv[3]);
    FILE *in = fopen(argv[1], "r");
    if (!in)
        return 2;
    char tag[4];
    int a[6];
    if (fscanf(in, "%3s %d %d %d %d %d %d", tag, &a[0], &a[1], &a[2], &a[3], &a[4], &a[5]) != 7 || strcmp(tag, "A"))
        return 2;
    g_bw = a[4];
    g_bh = a[5];
    while (g_n < MAXF) {
        struct frame *f = &g_f[g_n];
        int idx;
        long long pts;
        if (fscanf(in, "%3s %d %lld %d %d %d %d %lf %lf %lf %d %d %d %d", tag, &idx, &pts, &f->refresh, &f->rpu[0],
                   &f->rpu[1], &f->rpu[2], &f->min, &f->avg, &f->max, &f->active[0], &f->active[1], &f->active[2],
                   &f->active[3]) != 14)
            break;
        for (int i = 0; i < NG; ++i)
            if (fscanf(in, "%f", &f->grid[i]) != 1)
                return 2;
        ++g_n;
    }
    fclose(in);
    if (g_n < 100) {
        printf("FAIL: only %d pictures read\n", g_n);
        return 1;
    }

    /* the mastering peak in PQ, reckoned here from ST 2084 in double precision, and the 12-bit code under it (not
     * libplacebo's pl_hdr_rescale(): it works in floats and is a few millionths off, 2.3e-6 at 1000 cd/m2, where
     * the float that the map gives is within 3e-8 of the exact value) */
    const double bound_pq = pq_of(stat_peak);
    const unsigned bound = (unsigned)floor(bound_pq * 4095);
    if (dvbridge_scene_map_peak_code(stat_peak) != bound)
        printf("FAIL: bound: the code under the mastering peak is %u in the tree, %u reckoned here\n",
               dvbridge_scene_map_peak_code(stat_peak), bound);
    const float peaks[] = {100, 203, 600};
    struct mapping stat[3];
    for (int p = 0; p < 3; ++p)
        mapping_of(stat_peak, 0, peaks[p], &stat[p]);
    struct dvbridge_measured_params params = dvbridge_measured_default_params;
    params.avg_floor = 0; /* as Kodi measures for the mapping (SceneMeasureReady()) */
    struct dvbridge_measured *m = dvbridge_measured_create(&params);
    struct dvbridge_scene_map s;
    dvbridge_scene_map_reset(&s);
    struct count c_bound = {0}, c_peak = {0}, c_fall = {0}, c_ahead = {0}, c_rise = {0}, c_clip = {0},
                 c_near[3] = {{0}}, c_avg = {0}, c_cut_ahead = {0}, c_own = {0}, c_light = {0};
    unsigned want_avg = 0, kept = 0, told = 0, told_then = 0;
    unsigned mapped = 0, in_time = 0, rises = 0, ramped = 0, at_peak = 0, nearer[3] = {0}, judged[3] = {0};
    unsigned steps05[3] = {0}, steps1[3] = {0};
    double sum_new[3] = {0}, sum_stat[3] = {0};
    struct mapping cache[3], before[3];
    float cache_max = -1;
    bool have_prev = false, have_before = false;
    unsigned prev = 0, so_far = 0;
    int added = 0;
    for (int i = 0; i < g_n; ++i) {
        const struct frame *f = &g_f[i];
        while (added < g_n && added <= i + ahead) {
            const struct frame *q = &g_f[added];
            struct dvbridge_measured_picture pic = {0};
            pic.pts = added;
            pic.content = q->active[0] >= 0;
            pic.min = (float)(q->min / 4095);
            pic.avg = (float)(q->avg / 4095);
            pic.max = (float)(q->max / 4095);
            for (int k = 0; k < NG; ++k)
                pic.grid[k] = q->grid[k] / 4095;
            memcpy(pic.active, q->active, sizeof(pic.active));
            pic.blocks_w = g_bw;
            pic.blocks_h = g_bh;
            dvbridge_measured_add(m, &pic);
            ++added;
        }
        struct dvbridge_measured_l1 l1;
        const bool measured = dvbridge_measured_take(m, i, &l1);
        struct dvbridge_scene_map_picture now = {.measured = l1.measured, .refresh = l1.refresh,
                                                 .max_pq = l1.max_pq, .shown_max_pq = l1.shown_max_pq,
                                                 .static_peak = stat_peak};
        now.ahead_n = l1.ahead_n < DVBRIDGE_SCENE_MAP_AHEAD_MAX ? l1.ahead_n : DVBRIDGE_SCENE_MAP_AHEAD_MAX;
        for (unsigned k = 0; k < now.ahead_n; ++k)
            now.ahead_max_pq[k] = l1.ahead_max_pq[k];
        now.avg_pq = l1.avg_pq;
        now.ahead_cut = l1.ahead_cut;
        g_refresh[i] = l1.refresh;
        g_cut_ahead[i] = l1.ahead_cut;
        g_in_time[i] = measured;
        const bool was = s.present;
        float mx = 0;
        const bool present = dvbridge_scene_map_next(&s, &now, &mx);
        /* the average: on the first picture of a scene, its own, or the one before where a cut is told among the
         * pictures measured after it; below the brightest; held within the scene */
        if (l1.measured && (l1.refresh || !was)) {
            if (was && l1.ahead_cut)
                ++kept;
            else
                want_avg = l1.avg_pq;
            const unsigned top = s.max ? s.max - 1 : 0;
            want_avg = want_avg > top ? top : want_avg;
        }
        if (present && s.avg != want_avg)
            note(&c_avg, i);
        /* (the code it is mapped from: the peak itself held at the code under it) */
        const unsigned cur = present ? (unsigned)floorf(mx * 4095.0f + 1e-3f) : 0;
        /* the brightest of the scene up to this picture, as dvbridge_measured holds a scene (codes, floored at
         * 2081 as it floors its brightest), up to the mastering peak */
        const bool content = f->active[0] >= 0;
        unsigned own = own_of(f);
        if (l1.refresh)
            so_far = 0;
        if (own > so_far)
            so_far = own;
        /* the cut told ahead, against what dvbridge_measured tells of the pictures measured after it then: of its
         * scene, all of them that have content in the scene up to them (at most its count); else fewer than were
         * measured */
        if (measured && ahead > 0) {
            const int after = i + ahead < g_n ? ahead : g_n - 1 - i;
            unsigned acc = so_far, can = 0;
            for (int j = i + 1; j <= i + after; ++j) {
                const unsigned o = own_of(&g_f[j]);
                acc = o > acc ? o : acc;
                can += acc > 0;
            }
            can = can > DVBRIDGE_MEASURED_AHEAD_MAX ? DVBRIDGE_MEASURED_AHEAD_MAX : can;
            if (l1.ahead_cut ? l1.ahead_n >= (unsigned)after : l1.ahead_n != can)
                note(&c_cut_ahead, i);
        }
        /* (the brightest of the picture alone, of the number that was handed over: one half-way between two codes
         * can fall on either side when it becomes a float; none where it was not measured in time) */
        const unsigned handed = content ? code((float)(f->max / 4095)) : 0;
        if (l1.own_max_pq != (!measured || !content ? 0 : handed < 2081 ? 2081 : handed))
            note(&c_own, i);
        /* (and as it was measured, for who watches it: any light, with no floor, also of the black pictures that a film
         * opens with, which no scene has; none of one that came late) */
        if (l1.own_light != (ahead >= 0 ? (float)(f->max / 4095) : -1.0f))
            note(&c_light, i);
        own = own > bound ? bound : own;
        if (!present) {
            have_prev = have_before = false;
            continue;
        }
        ++mapped;
        in_time += measured;
        /* (1e-7: half the step of a float near the peak is 3e-8; one code is 2.4e-4) */
        if (mx > bound_pq + 1e-7)
            note(&c_bound, i);
        if (cur >= bound) {
            ++at_peak;
            if (fabs(mx - bound_pq) > 1e-7)
                note(&c_peak, i);
        } else if (mx != (float)cur / 4095.0f)
            note(&c_peak, i);
        if (have_prev && !l1.refresh) {
            if (cur < prev)
                note(&c_fall, i);
            if (cur > prev)
                ++rises;
            if (measured) {
                /* what this test reckons: the brightest of the scene so far, and the steps toward each light of
                 * the scene measured ahead (the pictures of no content add nothing, and are not told before the
                 * scene has any) */
                unsigned want = so_far > bound ? bound : so_far;
                want = want > prev ? want : prev;
                unsigned acc = so_far, k = 0;
                for (int j = i + 1; k < l1.ahead_n && k < DVBRIDGE_MEASURED_AHEAD_MAX && j < g_n; ++j) {
                    const unsigned o = own_of(&g_f[j]);
                    acc = o > acc ? o : acc;
                    if (!acc)
                        continue;
                    if (l1.ahead_max_pq[k] != acc)
                        note(&c_ahead, i);
                    const unsigned light = acc > bound ? bound : acc;
                    if (k < DVBRIDGE_SCENE_MAP_AHEAD_MAX && light > prev) {
                        const unsigned share = prev + (light - prev + k + 1) / (k + 2);
                        want = share > want ? share : want;
                    }
                    ++k;
                }
                if (cur != want)
                    note(&c_rise, i);
                ramped += cur > prev && cur > (so_far > bound ? bound : so_far);
            }
        }
        if (measured && content && own > cur)
            note(&c_clip, i);
        if (mx != cache_max) {
            if (cache_max >= 0) {
                for (int p = 0; p < 3; ++p)
                    before[p] = cache[p];
                have_before = true;
            }
            for (int p = 0; p < 3; ++p)
                mapping_of(stat_peak, mx, peaks[p], &cache[p]);
            /* a change of the curve within a scene, measured on this picture */
            if (have_before && have_prev && !l1.refresh && content)
                for (int p = 0; p < 3; ++p) {
                    const double c = change(&before[p], &cache[p], f);
                    steps05[p] += c > 0.5;
                    steps1[p] += c > 1.0;
                }
            cache_max = mx;
        }
        if (content) {
            for (int p = 0; p < 3; ++p) {
                const float peak_pq = pl_hdr_rescale(PL_HDR_NITS, PL_HDR_PQ, peaks[p]);
                const double en = off_master(&cache[p], f, peak_pq), es = off_master(&stat[p], f, peak_pq);
                if (en < 0)
                    continue;
                ++judged[p];
                sum_new[p] += en;
                sum_stat[p] += es;
                if (en > es + 0.0005)
                    note(&c_near[p], i);
                nearer[p] += en < es - 0.0005;
            }
        }
        prev = cur;
        have_prev = true;
    }
    dvbridge_measured_destroy(m);
    /* (the cuts told ahead of a picture measured in time, and how many of them a picture measured after it then
     * confirms, starting a scene when its own turn comes) */
    for (int i = 0; ahead > 0 && i < g_n; ++i) {
        if (!g_in_time[i] || !g_cut_ahead[i])
            continue;
        bool later = false;
        for (int j = i + 1; j <= i + ahead && j < g_n; ++j)
            later = later || g_refresh[j];
        ++told;
        told_then += later;
    }
    if (s.kept != kept)
        note(&c_avg, -1);
    printf("%d pictures, %u mapped by their scene (%u measured in time), %u scenes, %u rises within a scene (%u of "
           "them toward a light measured ahead; the map counts %u rises on a light, %u steps toward one); mastering "
           "peak %.0f cd/m2 = %u codes, %u pictures measured above it, %u mapped from it; %u pictures told a cut "
           "ahead (%u of them followed by a picture that starts a scene), %u scenes kept the average of the one "
           "before (the map counts %u)\n",
           g_n, mapped, in_time, s.scenes, rises, ramped, s.rises, s.ramps, stat_peak, bound, s.bounded, at_peak,
           told, told_then, kept, s.kept);
    for (int p = 0; p < 3; ++p)
        printf("changes of the curve within a scene at %.0f cd/m2: %u above 0.5 Delta E ITP, %u above 1\n", peaks[p],
               steps05[p], steps1[p]);
    if (mapped < (unsigned)g_n / 2 || !s.scenes) {
        printf("FAIL: fewer than half of the pictures mapped by their scene\n");
        ++failed;
    }
    say("bound: mapped from above the mastering peak", &c_bound, "bound: never mapped from above the mastering peak");
    say("peak: a scene at the mastering peak not mapped from the peak itself, or another not from its code", &c_peak,
        "peak: a scene at the mastering peak mapped from the peak itself, any other from its code");
    say("fall: the brightest fell within a scene", &c_fall, "fall: never down within a scene");
    say("ahead: the brightest of the scene up to a picture measured ahead not the one reckoned here", &c_ahead,
        "ahead: the brightest of the scene up to each picture measured ahead, as reckoned here");
    say("rise: other than the brightest of the scene so far or the step toward a light measured ahead", &c_rise,
        "rise: every picture measured in time mapped from the brightest of the scene up to it, or the step toward a "
        "light measured ahead");
    say("clip: a picture measured in time brighter than what it is mapped from", &c_clip,
        "clip: no picture measured in time brighter than what it is mapped from");
    say("average: not the one of the first picture of the scene, or not the one before kept where a cut is told "
        "ahead of that picture (-1: the count of scenes that kept it)", &c_avg,
        "average: that of the first picture of each scene, held within it, the one before kept where a cut is told "
        "among the pictures measured after that picture");
    say("light: the brightest of a picture alone not the one that was measured", &c_light,
        "light: the brightest of each picture alone, as it was measured, and none of one that came late");
    say("own: the brightest of a picture alone not the one reckoned here", &c_own,
        "own: the brightest of each picture alone, as reckoned here, and none of one that was measured late");
    if (ahead > 0)
        say("cut ahead: told with all the pictures measured after it told as of its scene, or not told with fewer",
            &c_cut_ahead, "cut ahead: told exactly where fewer of the pictures measured after it are told as of its "
            "scene than were measured");
    for (int p = 0; p < 3; ++p) {
        char what[160], ok[200];
        snprintf(what, sizeof(what), "nearer: %.0f cd/m2, mapped further from the master than by the static metadata",
                 peaks[p]);
        snprintf(ok, sizeof(ok),
                 "nearer: %.0f cd/m2, no picture further from the master than by the static metadata (%u of %u "
                 "nearer; mean %.3f against %.3f)",
                 peaks[p], nearer[p], judged[p], judged[p] ? sum_new[p] / judged[p] : 0,
                 judged[p] ? sum_stat[p] / judged[p] : 0);
        say(what, &c_near[p], ok);
    }
    printf("SCENES-DONE %s\n", failed ? "FAILED" : "PASSED");
    return 0;
}
