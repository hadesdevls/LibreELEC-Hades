/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Hades: the edges of the chroma cleaned (KODI_CHROMA_EDGES of gles_yuv2rgb_chroma.frag) in Kodi's own YUV shaders of a
 * tree, put together and drawn as chroma_shader_test.c does it, on the software GPU:
 *  1. against a model computed here in double precision: Lanczos 3 of each row and then of the column of their results,
 *     each held between the two samples around it as far as the steps between the samples of its calmer side are small
 *     beside those of the other (whole where that side is flat, not at all from an eighth of them), and what is less
 *     than a code of 8 bits beyond them left, up to two in part. On random chroma, edges (upright, level and
 *     slanted), a fine sine, a line and a slow ramp, in the four layouts, both shaders, two sizes and three sitings, and
 *     with samples of 10 bits in the low bits of 16;
 *  2. what it is for: an edge has no line beside it (not one code of 8 bits beyond its two colours, where Lanczos 3 alone
 *     goes eight or more past them), a sine of 5.25 samples is Lanczos 3's own to the last bit that a float keeps apart
 *     (a clamp to the two samples would cut its crests), and flat chroma stays flat.
 * usage: chroma_edges_test <Kodi tree>       (EGL surfaceless, OpenGL ES 3.1; each failure prints FAIL)
 */
#define main chroma_shader_main
#include "chroma_shader_test.c"
#undef main

enum pattern { RANDOM, UPRIGHT, LEVEL, SLANTED, SINE, LINE, RAMP, FLAT, PATTERNS };
static const char *PATTERN_NAMES[] = {"random", "upright edge", "level edge", "slanted edge", "sine", "line", "ramp", "flat"};

static double value(enum pattern p, int x, int y, unsigned *seed)
{
    switch (p) {
    case RANDOM:
        *seed = *seed * 1664525u + 1013904223u;
        return 0.1 + 0.8 * ((*seed >> 8) & 0xffff) / 65535.0;
    case UPRIGHT: return x < CW / 2 ? 0.3 : 0.7;
    case LEVEL: return y < CH / 2 ? 0.7 : 0.3;
    case SLANTED: return x * 3 + y * 5 < 100 ? 0.35 : 0.65;
    case SINE: return 0.5 + 0.2 * sin(2 * M_PI * x / 5.25) * sin(2 * M_PI * y / 5.25 + 0.7);
    case LINE: return x == 11 || y == 9 ? 0.75 : 0.4;
    case RAMP: return 0.3 + 0.01 * x + 0.004 * y;
    default: return 0.45;
    }
}

static double clean(double v, const double t[6], double codes)
{
    const double l = fmax(fabs(t[1] - t[0]), fabs(t[2] - t[1])), r = fmax(fabs(t[4] - t[3]), fabs(t[5] - t[4]));
    const double most = fmax(l, r), calm = most > 0 ? fmin(l, r) / most : 0;
    const double low = fmin(t[2], t[3]), high = fmax(t[2], t[3]);
    const double beyond = v < low ? low - v : v > high ? high - v : 0;
    const double whole = calm >= 0.125 ? 0 : 1 - 8 * calm;
    const double size = fabs(beyond) * codes - 1;
    return v + beyond * whole * (size < 0 ? 0 : size > 1 ? 1 : size);
}

static double cleaned(const double *plane, const struct siting *s, double tu, double tv, double codes)
{
    const double px = tu * CW - 0.5 + s->x, py = tv * CH - 0.5 + s->y;
    const int bx = (int)floor(px), by = (int)floor(py);
    double rows[6], col = 0, wy = 0;
    for (int j = 0; j < 6; ++j) {
        double t[6], row = 0, wx = 0;
        for (int i = 0; i < 6; ++i) {
            const double w = lanczos3(px - (bx - 2 + i));
            t[i] = sample(plane, bx - 2 + i, by - 2 + j);
            row += w * t[i];
            wx += w;
        }
        rows[j] = clean(row / wx, t, codes);
        const double w = lanczos3(py - (by - 2 + j));
        col += w * rows[j];
        wy += w;
    }
    return clean(col / wy, rows, codes);
}

/* the chroma of a pattern as the shader draws it: Cb the pattern, Cr the same turned over */
static float *drawn(const char *tree, int filt310, enum layout l, const struct siting *s, double scale, enum pattern p,
                    int edges, double unit, double codes, double scb[CW * CH], double scr[CW * CH], const char *what)
{
    unsigned seed = 77u + l;
    for (int y = 0; y < CH; ++y)
        for (int x = 0; x < CW; ++x) {
            cb[y * CW + x] = value(p, x, y, &seed) * unit;
            cr[y * CW + x] = (1 - value(p, x, y, &seed)) * unit;
            scb[y * CW + x] = stored(cb[y * CW + x], l);
            scr[y * CW + x] = stored(cr[y * CW + x], l);
        }
    MORE_DEFINES = edges ? "#define KODI_CHROMA_EDGES\n" : "";
    CHROMA_CODES = (float)codes;
    GLuint prog = program(tree, filt310, l, LANCZOS3, what);
    if (!prog)
        return NULL;
    check(!edges || glGetUniformLocation(prog, "m_chromaCodes") >= 0, "%s: the shader does not take m_chromaCodes", what);
    GLuint tex[3];
    glGenTextures(3, tex);
    GLuint keep = tex[2];
    upload(l, tex, 1);
    const int ow = (int)(W * scale + 0.5), oh = (int)(H * scale + 0.5);
    float *out = malloc((size_t)ow * oh * 4 * sizeof(float));
    if (!draw(prog, filt310, tex, s, ow, oh, out)) {
        check(0, "%s: not drawn", what);
        free(out);
        out = NULL;
    }
    tex[2] = keep;
    glDeleteTextures(3, tex);
    glDeleteProgram(prog);
    return out;
}

static void against_model(const char *tree, int filt310, enum layout l, const struct siting *s, double scale, enum pattern p,
                          double unit)
{
    char what[256];
    snprintf(what, sizeof(what), "%s %s, siting %s, %s, drawn %gx%s", filt310 ? "filter shader (3.1)" : "basic shader",
             LAYOUT_NAMES[l], s->name, PATTERN_NAMES[p], scale, unit < 1 ? ", 10 bits in the low ones of 16" : "");
    static double scb[CW * CH], scr[CW * CH];
    const double codes = 256 / unit;
    float *out = drawn(tree, filt310, l, s, scale, p, 1, unit, codes, scb, scr, what);
    if (!out)
        return;
    const int ow = (int)(W * scale + 0.5), oh = (int)(H * scale + 0.5);
    double worst = 0;
    for (int y = 0; y < oh; ++y)
        for (int x = 0; x < ow; ++x) {
            const double tu = (x + 0.5) / ow, tv = (y + 0.5) / oh;
            const float *o = out + ((size_t)y * ow + x) * 4;
            worst = fmax(worst, fabs(o[1] - cleaned(scb, s, tu, tv, codes)) / unit);
            worst = fmax(worst, fabs(o[2] - cleaned(scr, s, tu, tv, codes)) / unit);
        }
    /* (a sixth of a thousandth of a code of 8 bits is 6e-7; float rounding through the ratio of two small steps, more) */
    check(worst <= 1.5e-4, "%s: the chroma is %.6f from the model at most", what, worst);
    free(out);
}

/* how far what is drawn goes beyond the two colours of an edge, in codes of 8 bits */
static double past(const char *tree, enum pattern p, int edges)
{
    static double scb[CW * CH], scr[CW * CH];
    float *out = drawn(tree, 0, NV12_RRG, &SITINGS[0], 2.5, p, edges, 1, 256, scb, scr, "an edge");
    if (!out)
        return -1;
    double low = 1, high = 0, most = 0;
    for (int i = 0; i < CW * CH; ++i)
        low = fmin(low, scb[i]), high = fmax(high, scb[i]);
    for (int i = 0; i < 160 * 120; ++i)
        most = fmax(most, fmax(low - out[4 * i + 1], out[4 * i + 1] - high));
    free(out);
    return most * 256;
}

static void what_it_is_for(const char *tree)
{
    for (int p = UPRIGHT; p <= SLANTED; ++p) {
        const double plain = past(tree, (enum pattern)p, 0), cleanly = past(tree, (enum pattern)p, 1);
        printf("%s: %.2f codes past its colours with Lanczos 3, %.2f with its edges cleaned\n", PATTERN_NAMES[p], plain,
               cleanly);
        check(plain > 5, "%s: Lanczos 3 alone shows no line beside it (%.2f)", PATTERN_NAMES[p], plain);
        /* (a slanted one has the pattern of its steps on both sides here and there) */
        check(cleanly >= 0 && cleanly <= (p == SLANTED ? 3.0 : 1.01), "%s: %.2f codes past its colours", PATTERN_NAMES[p],
              cleanly);
    }
    static double scb[CW * CH], scr[CW * CH];
    for (int p = SINE; p <= FLAT; p += FLAT - SINE) {
        float *a = drawn(tree, 0, NV12_RRG, &SITINGS[0], 2.5, (enum pattern)p, 0, 1, 256, scb, scr, "a sine");
        float *b = drawn(tree, 0, NV12_RRG, &SITINGS[0], 2.5, (enum pattern)p, 1, 1, 256, scb, scr, "a sine");
        double most = 0, crest = 0;
        for (int i = 0; a && b && i < 160 * 120 * 4; ++i) {
            const int x = i / 4 % 160, y = i / 4 / 160;
            /* (away from the border, where the edge of the picture is repeated: flat ground) */
            if (x < 10 || y < 10 || x >= 150 || y >= 110)
                continue;
            most = fmax(most, fabs((double)a[i] - b[i]));
            crest = fmax(crest, fabs((double)b[i] - 0.5));
        }
        check(a && b && most <= 1e-6, "%s: %.7f from Lanczos 3", PATTERN_NAMES[p], most);
        check(p == FLAT || crest > 0.195, "the crests of the sine are cut: %.4f of 0.2", crest);
        free(a);
        free(b);
    }
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: chroma_edges_test <Kodi tree>\n");
        return 2;
    }
    if (!context())
        return 1;
    static const int SITED[] = {0, 1, 2}; /* left, centre, top-left */
    for (int l = NV12_RRG; l <= YV12; ++l)
        for (int p = RANDOM; p < PATTERNS; ++p)
            for (int k = 0; k < 3; ++k)
                for (int sc = 0; sc < 2; ++sc)
                    against_model(argv[1], 0, (enum layout)l, &SITINGS[SITED[k]], sc ? 2.5 : 1.0, (enum pattern)p, 1);
    for (int p = RANDOM; p < PATTERNS; ++p) {
        against_model(argv[1], 1, NV12_RRG, &SITINGS[0], 1.0, (enum pattern)p, 1);
        against_model(argv[1], 0, YV12_HI, &SITINGS[0], 2.5, (enum pattern)p, 1023.0 / 65535);
    }
    what_it_is_for(argv[1]);
    printf("%d checks, %d failed\n", checks, failures);
    printf("%s\n", failures ? "CHROMA-EDGES FAILED" : "CHROMA-EDGES PASSED");
    return failures ? 1 : 0;
}
