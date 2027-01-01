/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * The times that the user gives to the mapping within a scene (dvbridge_scene_map_picture::rise and fall), over pictures
 * made here: with none of them set, whatever else is told, the same bytes as without them; a fall and a rise that go
 * 95 % of the way in their time, as reckoned here in closed form, at 23.976 and at 60 pictures a second alike; a cut
 * taken at once; the same picture again, no change; never above the mastering peak nor under the picture's own. */
#include "dvbridge_scene_map.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int g_failures, g_checks;
static void check(int ok, const char *what)
{
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    ++g_checks;
    g_failures += !ok;
}

static unsigned long long g_seed = 20261222;
static unsigned any(unsigned most)
{
    g_seed = g_seed * 6364136223846793005ULL + 1442695040888963407ULL;
    return (unsigned)((g_seed >> 33) % (most + 1ULL));
}

/* what the map gives, in codes, for a picture of a scene (cut: its first); own: the brightest of the picture */
static double next(struct dvbridge_scene_map *s, bool cut, unsigned scene, unsigned own, float rise, float fall, float seconds)
{
    const struct dvbridge_scene_map_picture now = {.measured = true, .refresh = cut, .max_pq = scene, .shown_max_pq = scene,
                                                   .static_peak = 1000.0f, .avg_pq = 1000, .own_max_pq = own,
                                                   .rise = rise, .fall = fall, .seconds = seconds};
    float out = 0.0f;
    return dvbridge_scene_map_next(s, &now, &out) ? (double)out * 4095.0 : -1.0;
}

int main(void)
{
    const unsigned bound = dvbridge_scene_map_peak_code(1000.0f);
    /* A measured peak can reach the end of PQ even when there is no static peak to use. */
    {
        struct dvbridge_scene_map s;
        dvbridge_scene_map_reset(&s);
        struct dvbridge_scene_map_picture p = {.measured = true, .refresh = true, .max_pq = 4095,
                                               .shown_max_pq = 4095, .own_max_pq = 4095};
        float out = 0.0f;
        check(dvbridge_scene_map_next(&s, &p, &out) && out == 1.0f && !s.at_peak,
              "the top PQ code keeps its measurement without a static peak");
        p.static_peak = 10000.0f;
        check(dvbridge_scene_map_next(&s, &p, &out) && out == 1.0f && s.at_peak,
              "the top PQ code uses a declared peak of 10000 cd/m2");
        p.static_peak = 0.0f;
        p.max_pq = p.shown_max_pq = p.own_max_pq = 2400;
        p.rise = p.fall = 1.0f;
        p.seconds = 1.0f / 60.0f;
        check(dvbridge_scene_map_next(&s, &p, &out) && out == 2400.0f / 4095.0f && !s.at_peak,
              "a cut to a measured scene drops the old peak immediately");
    }
    /* nothing set: the same bytes, whatever the brightest of the picture and the time since the one before */
    {
        struct dvbridge_scene_map a, b;
        dvbridge_scene_map_reset(&a);
        dvbridge_scene_map_reset(&b);
        int same = 1;
        for (int i = 0; i < 20000; ++i) {
            struct dvbridge_scene_map_picture now = {.measured = any(20) != 0, .refresh = any(40) == 0, .max_pq = 2081 + any(1500),
                                                     .static_peak = any(1) ? 1000.0f : 4000.0f, .avg_pq = any(2000), .ahead_cut = any(9) == 0};
            now.shown_max_pq = any(1) ? now.max_pq : 2081 + any(1500);
            now.ahead_n = any(DVBRIDGE_SCENE_MAP_AHEAD_MAX);
            for (unsigned k = 0; k < now.ahead_n; ++k)
                now.ahead_max_pq[k] = 2081 + any(1500);
            float x = 0.0f, y = 0.0f;
            const bool p = dvbridge_scene_map_next(&a, &now, &x);
            now.own_max_pq = any(4095);
            now.seconds = (float)any(100) / 100.0f;
            const bool q = dvbridge_scene_map_next(&b, &now, &y);
            same = same && p == q && !memcmp(&x, &y, sizeof(x)) && a.max == b.max && a.avg == b.avg && a.at_peak == b.at_peak;
        }
        check(same, "with no time set, 20000 pictures: the same bytes, whatever else is told of them");
    }
    double at_two[2][2];
    for (int r = 0; r < 2; ++r) {
        const double rate = r ? 60.0 : 24000.0 / 1001.0;
        const float dt = (float)(1.0 / rate);
        const int n = (int)(5.0 * rate);
        /* a scene of 2900 that darkens to 2300 */
        struct dvbridge_scene_map s;
        dvbridge_scene_map_reset(&s);
        double far = 0.0, least = 1e9;
        int falls = 1;
        double before = next(&s, true, 2900, 2900, 0.0f, 2.0f, 0.0f);
        const int first = before == 2900.0 || fabs(before - 2900.0) < 1e-3;
        for (int i = 1; i <= n; ++i) {
            const double got = next(&s, false, 2900, 2300, 0.0f, 2.0f, dt), t = i / rate;
            far = fmax(far, fabs(got - (2300.0 + 600.0 * exp(-1.5 * t))));
            falls = falls && got < before;
            least = fmin(least, got);
            before = got;
            if (i == (int)lround(2.0 * rate))
                at_two[r][0] = got - (2300.0 + 600.0 * exp(-1.5 * t));
        }
        const double paused = next(&s, false, 2900, 2300, 0.0f, 2.0f, 0.0f);
        char what[200];
        snprintf(what, sizeof(what), "a fall of 2 s at %.3f pictures/s: at most %.3f codes from its closed form, down on every picture, never "
                 "under the picture's own (%.2f), and the same with the same picture again", rate, far, least);
        check(first && far < 0.05 && falls && least >= 2300.0 && fabs(paused - before) < 1e-3, what);
        /* and a light in it is taken at once: no time for the rise */
        check(fabs(next(&s, false, 3000, 3000, 0.0f, 2.0f, dt) - 3000.0) < 1e-3, "... a light that comes in is taken at once");
        /* a cut, to a darker scene and to a brighter one */
        const double dark = next(&s, true, 2200, 2200, 3.0f, 3.0f, dt), bright = next(&s, true, 3050, 3050, 3.0f, 3.0f, dt);
        check(fabs(dark - 2200.0) < 1e-3 && fabs(bright - 3050.0) < 1e-3, "... a cut is taken at once, darker or brighter");

        /* a rise with a time, and no fall */
        dvbridge_scene_map_reset(&s);
        next(&s, true, 2200, 2200, 1.0f, 0.0f, 0.0f);
        far = 0.0;
        double top = 0.0;
        for (int i = 1; i <= n; ++i) {
            const double got = next(&s, false, 3000, 3000, 1.0f, 0.0f, dt), t = i / rate;
            far = fmax(far, fabs(got - (3000.0 - 800.0 * exp(-3.0 * t))));
            top = fmax(top, got);
            if (i == (int)lround(rate))
                at_two[r][1] = got - (3000.0 - 800.0 * exp(-3.0 * t));
        }
        const double held = next(&s, false, 3000, 2100, 1.0f, 0.0f, 1.0f);
        snprintf(what, sizeof(what), "a rise of 1 s: at most %.3f codes from its closed form, never past the light, and it does not fall within "
                 "the scene", far);
        check(far < 0.05 && top <= 3000.0 + 1e-3 && held >= top - 1e-3, what);
        /* brighter than the display that mastered it */
        dvbridge_scene_map_reset(&s);
        double past = next(&s, true, 4000, 4000, 1.0f, 1.0f, 0.0f);
        for (int i = 0; i < n; ++i)
            past = fmax(past, next(&s, false, 4000, 4000, 1.0f, 1.0f, dt));
        check(past < bound + 1.0 && s.at_peak, "a scene at the mastering peak is mapped from the peak itself, with times too");
    }
    check(fabs(at_two[0][0] - at_two[1][0]) < 0.05 && fabs(at_two[0][1] - at_two[1][1]) < 0.05,
          "at 2 s of the fall and 1 s of the rise, the same at both rates");
    printf("SPEEDS: %d checks, %d failed\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
