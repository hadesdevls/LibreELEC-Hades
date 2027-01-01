// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
/* cuts_test.c: a scene cut given to dvbridge_measured (dvbridge_measured_take_cut(), which Kodi calls where HDR10+
 * sent as Dolby Vision has a cut of its own metadata) starts its scene on the picture of its time, also where the
 * measurement of the pictures around it comes late, as it does on a slow GPU. The pictures here have one grid, so
 * that nothing but the cuts given starts a scene; each case presents them in order (dvbridge_measured_take()) while
 * their measurements are given (dvbridge_measured_add()) at the times the case says, and reads the level 1 sent:
 *   late before  the picture before the cut is measured after the cut was given (both late): it stays in the scene
 *                before, and the scene of the cut does not take its light;
 *   never        the picture of the cut is never measured: the first one after it starts the scene;
 *   in time      the picture of the cut measured in time starts the scene on that picture, and only there;
 *   two late     two cuts given before any of their pictures is measured: each starts its own scene;
 *   reset        a seek drops a cut given and not yet used: no cut on a later picture of the same time.
 * usage: cuts_test      prints "ok:" and "FAIL:" lines, then "CUTS: <n> checks, <f> failed" */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "dvbridge_measured.h"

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

/* codes as dvbridge_measured sends a scene's brightest (at least 2081) */
static unsigned code(double v)
{
    const double c = floor(v * 4095 + 0.5);
    const unsigned u = c < 0 ? 0 : c > 4095 ? 4095 : (unsigned)c;
    return u < 2081 ? 2081 : u;
}

#define DIM 0.6
#define BRIGHT 0.75
#define BRIGHTEST 0.9

static void add(struct dvbridge_measured *m, double pts, double max)
{
    struct dvbridge_measured_picture p;
    memset(&p, 0, sizeof(p));
    p.pts = pts;
    p.content = true;
    p.min = 0.0f;
    p.avg = 0.3f;
    p.max = (float)max;
    for (int i = 0; i < DVBRIDGE_MEASURED_GRID; ++i)
        p.grid[i] = 0.3f;
    p.active[0] = 0;
    p.active[1] = 9;
    p.active[2] = 0;
    p.active[3] = 16;
    p.blocks_w = 16;
    p.blocks_h = 9;
    dvbridge_measured_add(m, &p);
}

/* the picture of pts presented: its level 1 (and whether it was measured in time) */
static struct dvbridge_measured_l1 take(struct dvbridge_measured *m, double pts, int cut, bool *found)
{
    struct dvbridge_measured_l1 l1;
    memset(&l1, 0, sizeof(l1));
    const bool f = cut ? dvbridge_measured_take_cut(m, pts, &l1) : dvbridge_measured_take(m, pts, &l1);
    if (found)
        *found = f;
    return l1;
}

int main(void)
{
    struct dvbridge_measured *m = dvbridge_measured_create(NULL);
    if (!m) {
        printf("FAIL: no dvbridge_measured\n");
        return 1;
    }
    struct dvbridge_measured_l1 l1;
    bool found;

    /* late before: 0 measured in time; 1 and 2 (the cut) presented before they are measured; 1 is the bright one */
    const char *c = "late before";
    dvbridge_measured_reset(m, false);
    add(m, 0, DIM);
    l1 = take(m, 0, 0, NULL);
    check(l1.own_light == (float)DIM, c, "picture 0 tells its own light as it was measured (thousandths of PQ)",
          (unsigned)(l1.own_light * 1000), (unsigned)((float)DIM * 1000));
    l1 = take(m, 1, 0, &found);
    check(!found, c, "picture 1 not measured in time (found 0)", found, 0);
    check(l1.own_light < 0, c, "picture 1 tells no light of its own, nor that of picture 0 (told 0)", l1.own_light >= 0, 0);
    take(m, 2, 1, &found);
    check(!found, c, "picture 2, the cut, not measured in time (found 0)", found, 0);
    add(m, 1, BRIGHT);
    add(m, 2, DIM);
    add(m, 3, DIM);
    l1 = take(m, 3, 0, &found);
    check(found, c, "picture 3 measured in time (found 1)", found, 1);
    check(l1.refresh, c, "picture 3 tells the cut found late (refresh)", l1.refresh, 1);
    check(l1.max_pq == code(DIM), c, "the scene of the cut has the light of pictures 2 and 3 only (max code)",
          l1.max_pq, code(DIM));
    l1 = take(m, 4, 0, NULL);
    check(!l1.refresh, c, "no cut on picture 4 (refresh)", l1.refresh, 0);

    /* never: the picture of the cut is never measured */
    c = "never";
    dvbridge_measured_reset(m, false);
    add(m, 0, BRIGHT);
    take(m, 0, 0, NULL);
    take(m, 1, 1, &found);
    check(!found, c, "picture 1, the cut, not measured (found 0)", found, 0);
    add(m, 2, DIM);
    add(m, 3, DIM);
    l1 = take(m, 2, 0, &found);
    check(found && l1.refresh, c, "picture 2 starts the scene (refresh)", l1.refresh, 1);
    check(l1.max_pq == code(DIM), c, "the scene from picture 2 has its own light (max code)", l1.max_pq,
          code(DIM));
    l1 = take(m, 3, 0, NULL);
    check(!l1.refresh, c, "no cut on picture 3 (refresh)", l1.refresh, 0);

    /* in time: every picture measured before it is presented */
    c = "in time";
    dvbridge_measured_reset(m, false);
    add(m, 0, BRIGHT);
    add(m, 1, DIM);
    add(m, 2, DIM);
    add(m, 3, DIM);
    l1 = take(m, 0, 0, NULL);
    l1 = take(m, 1, 1, &found);
    check(found && l1.refresh, c, "picture 1, the cut, starts the scene (refresh)", l1.refresh, 1);
    check(l1.max_pq == code(DIM), c, "the scene from picture 1 has its own light (max code)", l1.max_pq,
          code(DIM));
    l1 = take(m, 2, 0, NULL);
    check(!l1.refresh, c, "no cut on picture 2 (refresh)", l1.refresh, 0);

    /* two late: cuts at 1 and 3, both given before any of pictures 1 to 4 is measured; then 1 and 2 are measured
     * (2 brighter than 1, 0 the brightest), and later 3 and 5 (4 never) */
    c = "two late";
    dvbridge_measured_reset(m, false);
    add(m, 0, BRIGHTEST);
    take(m, 0, 0, NULL);
    take(m, 1, 1, NULL);
    take(m, 2, 0, NULL);
    take(m, 3, 1, NULL);
    add(m, 1, DIM);
    add(m, 2, BRIGHT);
    l1 = take(m, 4, 0, &found);
    check(!found, c, "picture 4 not measured (found 0)", found, 0);
    check(l1.refresh, c, "picture 4 tells the cut at 1 found late (refresh)", l1.refresh, 1);
    check(l1.max_pq == code(BRIGHT), c, "the scene of the cut at 1 has the light of pictures 1 and 2 only (max code)",
          l1.max_pq, code(BRIGHT));
    add(m, 3, DIM);
    add(m, 5, DIM);
    l1 = take(m, 5, 0, &found);
    check(found && l1.refresh, c, "picture 5 tells the cut at 3 found late (refresh)", l1.refresh, 1);
    check(l1.max_pq == code(DIM), c, "the scene of the cut at 3 has the light of pictures 3 and 5 only (max code)",
          l1.max_pq, code(DIM));

    /* reset: a cut given at 5 and not used, then a seek back to 0 */
    c = "reset";
    dvbridge_measured_reset(m, false);
    add(m, 0, DIM);
    take(m, 0, 0, NULL);
    take(m, 5, 1, NULL);
    dvbridge_measured_reset(m, true);
    for (int i = 0; i < 8; ++i)
        add(m, i, DIM);
    l1 = take(m, 0, 0, NULL);
    check(l1.refresh, c, "the first picture after the seek starts a scene (refresh)", l1.refresh, 1);
    for (int i = 1; i < 5; ++i)
        take(m, i, 0, NULL);
    l1 = take(m, 5, 0, NULL);
    check(!l1.refresh, c, "no cut on picture 5 after the seek (refresh)", l1.refresh, 0);

    /* The timestamp is copied, with no conversion. A change of time origin must not
     * change which picture goes into a scene. One part per million at six hours
     * exceeds one picture at 60 Hz. Include late and early GPU completion. */
    const double rates[] = {24000.0 / 1001, 24, 48, 60000.0 / 1001, 60, 120};
    const double hours[] = {0, 3, 6, 13, -13};
    for (unsigned r = 0; r < sizeof(rates) / sizeof(rates[0]); ++r) {
        for (unsigned h = 0; h < sizeof(hours) / sizeof(hours[0]); ++h) {
            const double now = hours[h] * 3600.0 * 1000000.0;
            const double step = 1000000.0 / rates[r];
            char label[64];
            snprintf(label, sizeof(label), "offset %.0f h at %.3f Hz", hours[h], rates[r]);
            dvbridge_measured_reset(m, false);
            add(m, now + step, BRIGHT);
            take(m, now, 0, &found);
            check(!found, label, "future reading stays queued", found, 0);
            l1 = take(m, now + step, 0, &found);
            check(found && l1.own_light == (float)BRIGHT, label, "next picture owns its reading",
                  found, 1);

            dvbridge_measured_reset(m, false);
            add(m, now - 2 * step, DIM);
            take(m, now - 2 * step, 0, NULL);
            add(m, now - step, BRIGHTEST);
            add(m, now, DIM);
            l1 = take(m, now, 1, &found);
            check(found && l1.own_light == (float)DIM, label, "cut owns its reading",
                  l1.own_max_pq, code(DIM));
            check(l1.refresh && l1.max_pq == code(DIM), label, "late highlight precedes the cut",
                  l1.max_pq, code(DIM));

            dvbridge_measured_reset(m, false);
            add(m, now + step, BRIGHT);
            found = dvbridge_measured_take_scene(m, now, &l1);
            check(!found, label, "no static peak, no future reading", found, 0);
            found = dvbridge_measured_take_scene(m, now + step, &l1);
            check(found && l1.own_light == (float)BRIGHT, label, "next scene reading kept", found, 1);
        }
    }

    dvbridge_measured_destroy(m);
    printf("CUTS: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
