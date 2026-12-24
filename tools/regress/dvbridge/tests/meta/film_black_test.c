// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
/* film_black_test.c: the black of a film whose black is grey (dvbridge_film_black.h), learned over the whole film. Over the
 * per-picture measurements of two streams (the inputs of scenes_test.c: the darkest of each picture and where its scenes
 * start) and over sequences made here:
 *   as they are    nothing is taken out of a film with a true black, from wherever it is started; nor of what is left of the
 *                  second stream without its scenes darker than a light, for each light: scenes that end at any;
 *   raised         the same streams with their black raised, by BT.2390's lift and by light added to the picture: it is
 *                  learned, not before its time, from a cut, never over what was raised, and what it is worth is told
 *                  (Delta E ITP, 720 times the difference in PQ, against the film before it was raised);
 *   fog            a long scene without a black, and a film that starts with one: nothing;
 *   back           a picture darker than all before takes it back at once;
 *   the curve      it rises, black to black and peak to peak.
 * usage: film_black_test <series a> <series b>      prints "ok:", "FAIL:" and "told:", then FILM-BLACK: <n> checks, <n> failed */
#include "dvbridge_film_black.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks, g_failed;
static void Check(int ok, const char *what)
{
    ++g_checks;
    g_failed += !ok;
    printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
}

#define MOST 20000
struct picture {
    float dark, scene, grid[144]; /* (the darkest of it, and of its scene) */
    int cut;
};
static struct picture g_a[MOST], g_b[MOST];

static int Read(const char *name, struct picture *p)
{
    FILE *f = fopen(name, "r");
    static char line[8192];
    int n = 0;
    while (f && n < MOST && fgets(line, sizeof(line), f)) {
        if (line[0] != 'F')
            continue;
        double v[13] = {0};
        char *at = line + 1;
        for (int i = 0; i < 13; ++i)
            v[i] = strtod(at, &at);
        for (int i = 0; i < 144; ++i)
            p[n].grid[i] = (float)(strtod(at, &at) / 4095);
        p[n].cut = n == 0 || v[2] != 0;
        /* (a black picture, or one before its measure: nothing) */
        p[n].dark = v[8] > 82 ? (float)(v[6] / 4095) : -1;
        ++n;
    }
    if (f)
        fclose(f);
    for (int i = 0, z; i < n; i = z) {
        float dark = 9;
        for (z = i; z < n && (z == i || !p[z].cut); ++z)
            if (p[z].dark >= 0)
                dark = fminf(dark, p[z].dark);
        for (int k = i; k < z; ++k)
            p[k].scene = dark;
    }
    return n;
}

static float Lift(float x, float black, bool light)
{
    if (!(x >= 0) || black <= 0)
        return x;
    if (!light)
        return x + black * powf(1 - x, 4);
    /* (the light of the black, added to that of the picture; in PQ, by the inverse of its curve) */
    const double m1 = 2610.0 / 16384, m2 = 2523.0 / 32, c1 = 3424.0 / 4096, c2 = 2413.0 / 128, c3 = 2392.0 / 128;
    double y = 0;
    for (int i = 0; i < 2; ++i) {
        const double e = pow(i ? black : x, 1 / m2);
        y += pow(fmax(e - c1, 0) / (c2 - c3 * e), 1 / m1);
    }
    y = pow(fmin(y, 1), m1);
    return (float)pow((c1 + c2 * y) / (1 + c3 * y), m2);
}

/* the film played for at least seconds, again from its start where it ends; what is taken out in the end, the most, and
 * the second and the picture of the first time */
struct played {
    float black, most, first, over;
    int on_cut;
    double before, after, worst_before, worst_after;
};
static struct played Play(const struct picture *p, int n, int start, float seconds, float rate, float black, bool light, float under)
{
    struct dvbridge_film_black f = {0};
    struct played r = {.first = -1, .on_cut = 1};
    long cells = 0;
    float at = 0;
    for (int i = start; at < seconds; ++i, at += 1 / rate) {
        const struct picture *q = &p[i % n];
        const float dark = q->scene >= under ? Lift(q->dark, black, light) : -1, was = f.black;
        const bool jump = i > start && i % n == 0;
        if (dark < 0)
            continue;
        const float out = dvbridge_film_black_next(&f, dark, q->cut || jump, i == start ? 0 : 1 / rate);
        if (out > was) {
            r.on_cut &= q->cut || jump;
            if (r.first < 0)
                r.first = at;
        }
        r.most = fmaxf(r.most, out);
        r.over = fmaxf(r.over, out - dark);
        if (black > 0 && out > 0 && i % 48 == 0)
            for (int k = 0; k < 144; ++k, ++cells) {
                const double x = q->grid[k], up = Lift((float)x, black, light);
                const double before = 720 * fabs(up - x), after = 720 * fabs(dvbridge_film_black_out(out, up) - x);
                r.before += before;
                r.after += after;
                r.worst_before = fmax(r.worst_before, before);
                r.worst_after = fmax(r.worst_after, after);
            }
    }
    r.black = f.black;
    if (cells) {
        r.before /= cells;
        r.after /= cells;
    }
    return r;
}

int main(int argc, char **argv)
{
    if (argc < 3)
        return 2;
    const int a = Read(argv[1], g_a), b = Read(argv[2], g_b);
    char what[400];
    float most = 0;
    int plays = 0;
    for (int start = 0; start < a; start += 487, ++plays)
        most = fmaxf(most, Play(g_a, a, start, 900, 24, 0, false, 0).most);
    for (int start = 0; start < b; start += 97, ++plays)
        most = fmaxf(most, Play(g_b, b, start, 900, 24, 0, false, 0).most);
    snprintf(what, sizeof(what), "as they are, %d and %d pictures from %d places, 15 minutes each: the most taken out is %.4f", a, b, plays,
             most);
    Check(a > 10000 && b > 2000 && most == 0, what);
    int learned = 0, tried = 0;
    for (int code = 20; code <= 300; code += 4, ++tried)
        learned += Play(g_b, b, 0, 1800, 24, 0, false, code / 4095.0f).most > 0;
    snprintf(what, sizeof(what), "of the second one without its scenes darker than a light, %d of %d lights are taken for its black", learned,
             tried);
    Check(learned == 0, what);
    for (int light = 0; light < 2; ++light)
        for (int film = 0; film < 2; ++film)
            for (float black = 0.02f; black < 0.09f; black += 0.03f) {
                const struct played r = Play(film ? g_b : g_a, film ? b : a, 0, 1800, 24, black, light, 0);
                snprintf(what, sizeof(what), "%s, raised by %.2f %s: learned %.4f at %.0f s, from a cut", film ? "the second" : "the first",
                         black, light ? "in light" : "as BT.2390", r.black, r.first);
                Check(r.first >= DVBRIDGE_FILM_BLACK_SECONDS && r.first < 600 && r.on_cut && r.over <= 1e-6f &&
                          fabsf(r.black - black) < 0.002f,
                      what);
                printf("told:   as raised it is %.2f (worst %.2f) Delta E ITP from the film; with the black taken out, %.2f (%.2f)\n", r.before,
                       r.worst_before, r.after, r.worst_after);
                /* (0.02 more on average: far under what can be told apart, where the film was hardly raised) */
                Check(r.after < r.before + 0.02 && r.worst_after < 0.55 * r.worst_before,
                      "... and it is nearer the film at its worst, and no further on average");
            }
    /* fog */
    struct dvbridge_film_black f = {0};
    float out = 0;
    for (int i = 0; i < 24 * 900; ++i)
        out = fmaxf(out, dvbridge_film_black_next(&f, 0.06f + 0.0001f * (i % 7), i == 0, i ? 1 / 24.0f : 0));
    Check(out == 0, "one scene in fog of 15 minutes has no black of its own");
    for (int i = 0; i < 24 * 400; ++i)
        out = fmaxf(out, dvbridge_film_black_next(&f, 0.0f, i % 96 == 0, 1 / 24.0f));
    Check(out == 0, "... nor has the film after it");
    memset(&f, 0, sizeof(f));
    for (int i = 0; i < 24 * 400; ++i)
        out = fmaxf(out, dvbridge_film_black_next(&f, 0.05f + 0.013f * (i / 96 % 7), i % 96 == 0, 1 / 24.0f));
    Check(out == 0, "scenes in fog, each with its own light, have none");
    /* back */
    memset(&f, 0, sizeof(f));
    for (int i = 0; i < 24 * 400; ++i)
        out = dvbridge_film_black_next(&f, 0.05f, i % 96 == 0, 1 / 24.0f);
    Check(out == 0.05f, "a film whose scenes all end at one light has its black there");
    Check(dvbridge_film_black_next(&f, 0.03f, false, 1 / 24.0f) == 0.03f, "a darker picture takes it back at once, to what it has");
    Check(dvbridge_film_black_next(&f, 0.0f, false, 1 / 24.0f) == 0.0f, "... and one with a true black, all of it");
    for (int i = 0; i < 24 * 900; ++i)
        out = dvbridge_film_black_next(&f, 0.05f, i % 96 == 0, 1 / 24.0f);
    Check(out == 0, "... for the rest of the film");
    Check(dvbridge_film_black_next(&f, NAN, true, 1) == 0 && dvbridge_film_black_next(&f, -1, true, 1) == 0, "a picture that was not measured says nothing");
    /* the curve */
    int rises = 1;
    for (float black = 0.012f; black <= 0.12f; black += 0.004f) {
        double last = -1;
        for (int i = 0; i <= 4095; ++i) {
            const double y = dvbridge_film_black_out(black, i / 4095.0);
            rises &= i / 4095.0 <= black ? y <= 1e-7 : y > last;
            last = y;
        }
        rises &= fabs(last - 1) < 1e-12 && dvbridge_film_black_out(0, black) == black;
    }
    Check(rises, "it rises, from black to black and from peak to peak, and with none every value is itself");
    printf("FILM-BLACK: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
