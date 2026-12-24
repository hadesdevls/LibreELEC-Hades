// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
/* burnt_test.c: a subtitle burnt into an HDR10 film, and its black bars, left out of the measurement of its scenes
 * (dvbridge_measured_params.leave_burnt), on the pictures of real streams, with their own light and with a quarter, a
 * 16th and a 64th of it (the scenes of a film are mostly darker than those of these streams). Each picture is measured
 * here as the GPU measures it (2x2 means of R'G'B'), as it is and with things drawn on it:
 *   film      the picture as it is: nothing is left out of any (what is left out by mistake is counted and its cost told);
 *   lines     one and two lines of text of 100 to 1000 cd/m2 with a black outline: wherever they raise the scene enough
 *             to be seen (RAISED), it is measured as without them;
 *   lights    what is no text: a lamp with its halo, a flat window, a bright line across the picture, a wall of light, a
 *             title in the middle of the picture, small lights in a row: none is left out;
 *   bars      a picture with bars in a stream that has filled the whole picture: its average is that of its picture, and
 *             never under the one it had where the picture is dark at an edge, which says nothing of bars;
 *   shot      a line that comes and goes within a shot: the brightest of its scene does not move.
 * What it is worth is told as Delta E ITP (720 times the difference in PQ, on neutral values) between the picture mapped
 * with BT.2390, as the bridge sets it, by its scene as measured with the text and by the scene of the same picture without
 * it, on displays of 100, 203 and 600 cd/m2: the mean of all places of the picture outside the text, and the worst.
 * usage: burnt_test <every> <stream>...      prints "ok:", "FAIL:" and "told:" lines, then BURNT: <n> checks, <n> failed */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libplacebo/tone_mapping.h>

#include "dvbridge_measured.h"

#define B DVBRIDGE_MEASURED_BANDS
#define K DVBRIDGE_MEASURED_COLUMN_BANDS

static int g_checks, g_failed;
static void Check(int ok, const char *what)
{
    ++g_checks;
    if (!ok)
        ++g_failed;
    if (!ok || !strncmp(what, "all", 3))
        printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
}

static double Pq(double nits)
{
    const double y = pow(nits / 10000.0, 2610.0 / 16384);
    return pow((3424.0 / 4096 + 2413.0 / 128 * y) / (1 + 2392.0 / 128 * y), 2523.0 / 32);
}

/* a picture as the measurement sees it: of each block, the brightest and the darkest of its R'G'B' */
struct image {
    int w, h; /* blocks */
    float *max, *min;
};
struct raw {
    float *rows, *columns;
    struct dvbridge_measured_raw raw;
};

static struct image Of(const AVFrame *f)
{
    struct image i = {f->width / 2, f->height / 2, NULL, NULL};
    i.max = malloc(sizeof(float) * i.w * i.h);
    i.min = malloc(sizeof(float) * i.w * i.h);
    for (int y = 0; y < i.h; ++y)
        for (int x = 0; x < i.w; ++x) {
            const uint16_t *a = (const uint16_t *)(f->data[0] + (ptrdiff_t)f->linesize[0] * 2 * y) + 2 * x;
            const uint16_t *b = (const uint16_t *)((const uint8_t *)a + f->linesize[0]);
            const float l = ((a[0] + a[1] + b[0] + b[1]) / 4.0f - 64) / 876;
            const float cb = (((const uint16_t *)(f->data[1] + (ptrdiff_t)f->linesize[1] * y))[x] - 512) / 896.0f;
            const float cr = (((const uint16_t *)(f->data[2] + (ptrdiff_t)f->linesize[2] * y))[x] - 512) / 896.0f;
            const float r = l + 1.4746f * cr, g = l - 0.16455313f * cb - 0.57135313f * cr, u = l + 1.8814f * cb;
            i.max[y * i.w + x] = fminf(fmaxf(fmaxf(fmaxf(r, g), u), 0), 1);
            i.min[y * i.w + x] = fminf(fmaxf(fminf(fminf(r, g), u), 0), 1);
        }
    return i;
}
/* the same picture with less light */
static void Dim(struct image *i, double light)
{
    static float to[4097];
    static double of = 0;
    if (light == 1)
        return;
    if (of != light) {
        of = light;
        for (int k = 0; k <= 4096; ++k) {
            const double e = pow(k / 4096.0, 32 / 2523.0);
            to[k] = (float)Pq(10000 * light * pow(fmax(e - 3424.0 / 4096, 0) / (2413.0 / 128 - 2392.0 / 128 * e), 16384 / 2610.0));
        }
    }
    float *part[2] = {i->max, i->min};
    for (int p = 0; p < 2; ++p)
        for (int k = 0; k < i->w * i->h; ++k) {
            const float at = part[p][k] * 4096;
            const int n = at < 4095 ? (int)at : 4095;
            part[p][k] = to[n] + (at - n) * (to[n + 1] - to[n]);
        }
}
static struct image Copy(const struct image *o)
{
    struct image i = {o->w, o->h, malloc(sizeof(float) * o->w * o->h), malloc(sizeof(float) * o->w * o->h)};
    memcpy(i.max, o->max, sizeof(float) * o->w * o->h);
    memcpy(i.min, o->min, sizeof(float) * o->w * o->h);
    return i;
}
static void Free(struct image *i)
{
    free(i->max);
    free(i->min);
}
static void Put(struct image *i, int x, int y, float v)
{
    if (x >= 0 && y >= 0 && x < i->w && y < i->h)
        i->max[y * i->w + x] = i->min[y * i->w + x] = fminf(fmaxf(v, 0), 1);
}

static void Measure(struct raw *r, const struct image *i, const struct dvbridge_measured *m, double pts)
{
    r->rows = realloc(r->rows, sizeof(float) * i->h * B * 4);
    r->columns = realloc(r->columns, sizeof(float) * i->w * K);
    r->raw = (struct dvbridge_measured_raw){.pts = pts, .blocks_w = i->w, .blocks_h = i->h, .rows = r->rows, .columns = r->columns};
    dvbridge_measured_window(m, i->w, r->raw.window);
    memset(r->columns, 0, sizeof(float) * i->w * K);
    for (int y = 0; y < i->h; ++y)
        for (int b = 0; b < B; ++b) {
            float *v = &r->rows[(y * B + b) * 4];
            v[0] = v[1] = v[3] = 0;
            v[2] = 2;
            for (int x = b * i->w / B; x < (b + 1) * i->w / B; ++x) {
                const float a = i->max[y * i->w + x], z = i->min[y * i->w + x];
                v[3] = fmaxf(v[3], a);
                float *c = &r->columns[x * K + y * K / i->h];
                *c = fmaxf(*c, a);
                if (x < r->raw.window[0] || x >= r->raw.window[1])
                    continue;
                v[0] = fmaxf(v[0], a);
                v[1] += a;
                v[2] = fminf(v[2], z);
            }
        }
}

/* what one picture gives, with what is burnt into it left out or not */
static struct dvbridge_measured *Module(bool leave)
{
    struct dvbridge_measured_params p = dvbridge_measured_default_params;
    p.avg_floor = 0;
    p.leave_burnt = leave;
    return dvbridge_measured_create(&p);
}
static struct dvbridge_measured_picture Reduced(const struct image *i, bool leave, const struct image *area)
{
    static struct raw r;
    struct dvbridge_measured *m = Module(leave);
    struct dvbridge_measured_picture p = {0};
    if (area) {
        Measure(&r, area, m, 0);
        dvbridge_measured_reduce(m, &r.raw, &p);
    }
    Measure(&r, i, m, 1);
    dvbridge_measured_reduce(m, &r.raw, &p);
    dvbridge_measured_destroy(m);
    return p;
}

/* Letters, 5 by 7, for lines of text as wide and as tall as those of a film; an outline of black around the strokes */
static const char *const LETTERS[] = {
    "01110100011000111111100011000110001", "11110100011000111110100011000111110", "01110100011000010000100001000101110",
    "11110100011000110001100011000111110", "11111100001000011110100001000011111", "11111100001000011110100001000010000",
    "10001110011010110011100011000110001", "01110100011000110001100011000101110", "11110100011000111110101001001010001",
    "01111100001000001110000010000111110", "11111001000010000100001000010000100", "10001100011000110001100011000101110"};
static void Text(struct image *i, const char *line, int top, int high, double nits, int seed)
{
    const float level = (float)Pq(nits), pixel = high / 7.0f;
    const int n = (int)strlen(line);
    const float wide = n * 6 * pixel, left = (i->w - wide) / 2;
    for (int pass = 0; pass < 2; ++pass) /* the outline, then the strokes */
        for (int y = -3; y < high + 3; ++y)
            for (int x = -3; x < (int)wide + 3; ++x) {
                bool in = false;
                for (int d = 0; d < (pass ? 1 : 25) && !in; ++d) {
                    const float px = (x + (pass ? 0 : d % 5 - 2)) / pixel, py = (y + (pass ? 0 : d / 5 - 2)) / pixel;
                    if (px < 0 || py < 0 || py >= 7 || px >= n * 6)
                        continue;
                    const int c = (int)(px / 6), gx = (int)px % 6, gy = (int)py;
                    in = line[c] != ' ' && gx < 5 && LETTERS[(line[c] - 'A') % 12][gy * 5 + gx] == '1';
                }
                seed = seed * 1103515245 + 12345;
                if (in)
                    Put(i, (int)left + x, top + y, pass ? level + (((seed >> 16) & 7) - 3.5f) / 1023 : 0);
            }
}

static double Curve(double x, double max_pq, double peak)
{
    if (max_pq <= Pq(peak))
        return x;
    struct pl_tone_map_params p = {.function = &pl_tone_map_bt2390, .constants = {PL_TONE_MAP_CONSTANTS}, .input_scaling = PL_HDR_PQ,
                                   .output_scaling = PL_HDR_PQ, .lut_size = 1024, .input_max = (float)max_pq,
                                   .output_max = (float)Pq(peak)};
    p.constants.knee_offset = 0.5f;
    static struct { double max, peak; float lut[1024]; } kept[64];
    const int slot = (int)(max_pq * 4095 + 0.5) % 21 * 3 + (peak < 150 ? 0 : peak < 400 ? 1 : 2);
    if (kept[slot].max != max_pq || kept[slot].peak != peak) {
        pl_tone_map_generate(kept[slot].lut, &p);
        kept[slot].max = max_pq;
        kept[slot].peak = peak;
    }
    const double at = fmin(x / max_pq, 1) * 1023;
    const int k = (int)at < 1022 ? (int)at : 1022;
    return kept[slot].lut[k] + (at - k) * ((double)kept[slot].lut[k + 1] - (double)kept[slot].lut[k]);
}
#define SEEN 1.0 /* Delta E ITP: about the least that can be told apart */
/* (what a text raises a scene by, in PQ, from which it is to be left out: under it the picture moves by less than that) */
#define RAISED (64.0 / 4095)
static double Mapped(float max) /* the brightest that a scene is mapped from: codes() */
{
    return fmax(floor((double)max * 4095 + 0.5), 2081) / 4095;
}

struct cost {
    double mean, worst;
    long n;
};
/* the picture mapped by a scene of that brightest against by the one it should have */
static void Cost(struct cost *c, const struct image *i, float max, float right, double peak, const int rows[2])
{
    const double a = Mapped(max), b = Mapped(right);
    double sum = 0;
    long n = 0;
    for (int y = 1; a != b && y < i->h; y += 9)
        for (int x = 1; x < i->w; x += 9) {
            if (y >= rows[0] && y < rows[1])
                continue;
            const double v = i->max[y * i->w + x], e = 720 * fabs(Curve(v, a, peak) - Curve(v, b, peak));
            sum += e;
            ++n;
            c->worst = fmax(c->worst, e);
        }
    c->mean += n ? sum / n : 0;
    ++c->n;
}

static bool Same(float a, float b, double codes)
{
    return fabs((double)a - (double)b) * 4095 <= codes;
}

int main(int argc, char **argv)
{
    if (argc < 3)
        return 2;
    const int every = atoi(argv[1]);
    static const double NITS[] = {100, 150, 203, 300, 500, 1000}, PEAKS[] = {100, 203, 600};
    static const char *const LIGHT[] = {"a lamp with its halo", "a flat window", "a line of light", "a wall of light",
                                        "a title in the middle", "small lights in a row"};
    static const double LIGHTS[] = {1, 1 / 4.0, 1 / 16.0, 1 / 64.0};
    long pictures = 0, mistaken = 0, lines = 0, left_out = 0, told_wrong = 0, needed = 0, lights = 0, light_out[6] = {0}, bars = 0,
         bars_bad = 0;
    struct cost before[3] = {{0}}, after[3] = {{0}}, wrong[3] = {{0}};
    struct image *shot = NULL;
    long in_shot = 0;
    for (int a = 2; a < argc; ++a) {
        AVFormatContext *in = NULL;
        const AVCodec *codec;
        if (avformat_open_input(&in, argv[a], NULL, NULL) < 0 || avformat_find_stream_info(in, NULL) < 0)
            return 2;
        const int track = av_find_best_stream(in, AVMEDIA_TYPE_VIDEO, -1, -1, &codec, 0);
        AVCodecContext *dec = avcodec_alloc_context3(codec);
        avcodec_parameters_to_context(dec, in->streams[track]->codecpar);
        dec->thread_count = 6;
        if (avcodec_open2(dec, codec, NULL) < 0)
            return 2;
        AVPacket *pkt = av_packet_alloc();
        AVFrame *f = av_frame_alloc();
        long n = 0, of = 0;
        for (int end = 0; !end;) {
            end = av_read_frame(in, pkt) < 0;
            if (!end && pkt->stream_index != track) {
                av_packet_unref(pkt);
                continue;
            }
            avcodec_send_packet(dec, end ? NULL : pkt);
            av_packet_unref(pkt);
            while (avcodec_receive_frame(dec, f) >= 0) {
                const long at = n++;
                const bool of_shot = a == 2 && at < 24; /* (one after the other, with a 16th of their light) */
                if (f->format != AV_PIX_FMT_YUV420P10 || (at % every && !of_shot)) {
                    av_frame_unref(f);
                    continue;
                }
                struct image i = Of(f);
                av_frame_unref(f);
                if (of_shot) {
                    shot = realloc(shot, sizeof(*shot) * (in_shot + 1));
                    shot[in_shot] = Copy(&i);
                    Dim(&shot[in_shot++], LIGHTS[2]);
                }
                if (at % every) {
                    Free(&i);
                    continue;
                }
                struct dvbridge_measured_picture clean;
                /* (the picture with each light; what is drawn on it, on one of them in turn: the last one here) */
                for (int l = 0; l < 4; ++l) {
                    struct image as = Copy(&i);
                    Dim(&as, LIGHTS[(of + 1 + l) % 4]);
                    clean = Reduced(&as, false, NULL);
                    const struct dvbridge_measured_picture kept = Reduced(&as, true, NULL);
                    ++pictures;
                    if (kept.burnt[1] || kept.max != clean.max) {
                        ++mistaken;
                        for (int d = 0; d < 3; ++d)
                            Cost(&wrong[d], &as, kept.max, clean.max, PEAKS[d], kept.burnt);
                    }
                    if (memcmp(kept.grid, clean.grid, sizeof(kept.grid)))
                        ++told_wrong;
                    if (l == 3) {
                        Free(&i);
                        i = as;
                    } else
                        Free(&as);
                }
                ++of;
                /* lines of text */
                for (int t = 0; t < 12; ++t) {
                    struct image s = Copy(&i);
                    const int high = i.h * (t & 1 ? 40 : 34) / 1000, foot = i.h * (t < 6 ? 93 : 88) / 100;
                    if (t & 1)
                        Text(&s, "MIENTRAS LLUEVE", foot - high * 5 / 2, high, NITS[t / 2], t);
                    Text(&s, "LA CASA DEL FARO SIGUE", foot - high, high, NITS[t / 2], t + 7);
                    const struct dvbridge_measured_picture with = Reduced(&s, false, NULL), out = Reduced(&s, true, NULL);
                    const int rows[2] = {foot - high * 3, foot + 4};
                    ++lines;
                    /* (what counts: what the scene is mapped from. A text under the brightest of the picture changes
                     * nothing, and where it covers that brightest there is nothing to know it by) */
                    float right = 0, seen = 0; /* ... the brightest outside its rows, and of all that the text leaves to be seen */
                    for (int y = 0; y < i.h; ++y)
                        for (int x = 0; x < i.w; ++x) {
                            const int k = y * i.w + x;
                            if (y < rows[0] || y >= rows[1])
                                right = fmaxf(right, i.max[k]);
                            if (s.max[k] == i.max[k] && s.min[k] == i.min[k])
                                seen = fmaxf(seen, i.max[k]);
                        }
                    const bool matters = Mapped(with.max) > Mapped(right) + RAISED;
                    needed += matters;
                    if (matters && !(Mapped(out.max) <= Mapped(clean.max) + 1.5 / 4095 && out.burnt[1]) && ++left_out)
                        printf("told: still raised: picture %ld with light 1/%.0f, line %d of %.0f cd/m2: %.0f, without it %.0f "
                               "(%.0f outside its rows), left out %d-%d\n",
                               at, 1 / LIGHTS[(of + 3) % 4], t, NITS[t / 2], out.max * 4095.0, clean.max * 4095.0, right * 4095.0,
                               out.burnt[0], out.burnt[1]);
                    if (!matters && Mapped(out.max) < Mapped(right) - 1.5 / 4095)
                        ++told_wrong;
                    if (matters)
                        for (int d = 0; d < 3; ++d) {
                            Cost(&before[d], &i, with.max, seen, PEAKS[d], rows);
                            Cost(&after[d], &i, out.max, seen, PEAKS[d], rows);
                        }
                    Free(&s);
                }
                /* lights that are no text, brighter than the picture */
                for (int l = 0; l < 6; ++l) {
                    struct image s = Copy(&i);
                    const float top = fminf(fmaxf(clean.max + 0.08f, (float)Pq(400)), 1);
                    const int cx = i.w / 2, cy = l == 4 ? i.h / 2 : i.h * 4 / 5;
                    if (l == 4)
                        Text(&s, "EL FARO", cy - i.h / 40, i.h / 20, 1000, 3);
                    else
                        for (int y = 0; y < i.h; ++y)
                            for (int x = 0; x < i.w; ++x) {
                                const float dx = (float)(x - cx) / i.h, dy = (float)(y - cy) / i.h, e = hypotf(dx, dy);
                                float v = 0;
                                if (l == 0)
                                    v = top * expf(-e * e * 400);
                                else if (l == 1)
                                    v = fabsf(dx) < 0.2f && fabsf(dy) < 0.06f ? top : 0;
                                else if (l == 2)
                                    v = fabsf(dy) < 0.0015f && fabsf(dx) < 0.5f ? top : 0;
                                else if (l == 3)
                                    v = fabsf(dx) < 0.3f && fabsf(dy) < 0.15f ? top - 0.03f * e : 0;
                                else
                                    v = fabsf(dx) < 0.5f && fabsf(dy) < 0.006f && (x - cx + 10 * i.h) % (i.h / 12) < i.h / 90 ? top : 0;
                                if (v > i.max[y * i.w + x])
                                    Put(&s, x, y, v);
                            }
                    const struct dvbridge_measured_picture out = Reduced(&s, true, NULL), all = Reduced(&s, false, NULL);
                    ++lights;
                    light_out[l] += out.burnt[1] != 0 || out.max != all.max;
                    Free(&s);
                }
                /* the bars of a picture of 2.39:1 in a stream that has filled the whole picture */
                {
                    struct image s = Copy(&i);
                    const int bar = i.h / 8;
                    for (int y = 0; y < i.h; ++y)
                        for (int x = 0; (y < bar || y >= i.h - bar) && x < i.w; ++x)
                            Put(&s, x, y, 0);
                    struct image full = Copy(&i);
                    for (int y = 0; y < i.h; ++y)
                        for (int x = 0; x < i.w; ++x)
                            Put(&full, x, y, 0.3f);
                    const struct dvbridge_measured_picture out = Reduced(&s, true, &full), alone = Reduced(&s, true, NULL),
                                                           all = Reduced(&s, false, &full);
                    /* (a picture dark at an edge says nothing of bars: its average is the one it had, or that of what is lit) */
                    const bool told = alone.active[0] == bar && alone.active[1] == i.h - bar &&
                                      abs(alone.active[2] - (i.w - alone.active[3])) <= 4;
                    bars += told;
                    if (out.max != all.max || (told ? !Same(out.avg, alone.avg, 1) || !(all.avg < out.avg) : out.avg < all.avg)) {
                        ++bars_bad;
                        printf("told: a wrong average: picture %ld with light 1/%.0f: %.1f, alone %.1f, with its bars %.1f; %.0f and %.0f\n",
                               at, 1 / LIGHTS[(of + 3) % 4], out.avg * 4095.0, alone.avg * 4095.0, all.avg * 4095.0,
                               out.max * 4095.0, all.max * 4095.0);
                    }
                    Free(&s);
                    Free(&full);
                }
                Free(&i);
            }
        }
        printf("told: %ld pictures of %s, each with four lights\n", of, strrchr(argv[a], '/') ? strrchr(argv[a], '/') + 1 : argv[a]);
        av_frame_free(&f);
        av_packet_free(&pkt);
        avcodec_free_context(&dec);
        avformat_close_input(&in);
    }
    char what[400];
    snprintf(what, sizeof(what), "all %ld pictures as they are: something left out of %ld", pictures, mistaken);
    Check(pictures > 40 && mistaken == 0, what);
    snprintf(what, sizeof(what), "all lines of text: %ld, of which %ld raise the scene; %ld of those still do", lines, needed, left_out);
    Check(needed * 4 > lines && left_out == 0, what);
    snprintf(what, sizeof(what), "all that is no text of the scene stays, and the grid of the cuts: %ld changed", told_wrong);
    Check(told_wrong == 0, what);
    for (int l = 0; l < 6; ++l) {
        snprintf(what, sizeof(what), "all of the lights are of the film: %s, left out of %ld of %ld", LIGHT[l], light_out[l], lights / 6);
        Check(light_out[l] == 0, what);
    }
    snprintf(what, sizeof(what), "all of the bars: %ld pictures of 2.39:1 in a stream of 16:9, %ld with an average that is not theirs", bars, bars_bad);
    Check(bars > 10 && bars_bad == 0, what);
    /* a line that comes and goes within a shot */
    unsigned moved = 0, moved_before = 0;
    for (int leave = 0; leave < 2; ++leave) {
        struct dvbridge_measured *with = Module(leave), *without = Module(leave);
        static struct raw r;
        for (long k = 0; k < in_shot; ++k) {
            struct image s = Copy(&shot[k]);
            if (k >= 8 && k < 16)
                Text(&s, "LA CASA DEL FARO SIGUE", s.h * 88 / 100, s.h / 28, 1000, 5);
            struct dvbridge_measured_picture p;
            struct dvbridge_measured_l1 l1, l2;
            Measure(&r, &s, with, (double)k);
            dvbridge_measured_reduce(with, &r.raw, &p);
            dvbridge_measured_add(with, &p);
            dvbridge_measured_take(with, (double)k, &l1);
            Measure(&r, &shot[k], without, (double)k);
            dvbridge_measured_reduce(without, &r.raw, &p);
            dvbridge_measured_add(without, &p);
            dvbridge_measured_take(without, (double)k, &l2);
            *(leave ? &moved : &moved_before) += l1.max_pq > l2.max_pq + 1;
            Free(&s);
        }
        dvbridge_measured_destroy(with);
        dvbridge_measured_destroy(without);
    }
    snprintf(what, sizeof(what), "all of a shot with a line of 1000 cd/m2 in 8 of its pictures: %u of %ld mapped from the text (%u without this)",
             moved, in_shot, moved_before);
    Check(moved == 0 && moved_before > 0, what);
    for (int d = 0; d < 3; ++d) {
        printf("told: a display of %.0f cd/m2, the picture around the text against without it: mean %.3f and worst %.2f Delta E ITP; "
               "with the text left out %.3f and %.2f; pictures mistaken: mean %.3f, worst %.2f\n",
               PEAKS[d], before[d].n ? before[d].mean / before[d].n : 0, before[d].worst, after[d].n ? after[d].mean / after[d].n : 0,
               after[d].worst, wrong[d].n ? wrong[d].mean / wrong[d].n : 0, wrong[d].worst);
        /* (not to the last code: what the picture has between the letters goes with them) */
        Check(after[d].worst < SEEN, "the picture around a text is mapped as without it, to within what can be seen");
    }
    printf("BURNT: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
