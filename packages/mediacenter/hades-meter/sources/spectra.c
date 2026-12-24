/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * The light of each kind of display.
 *
 * A meter with three filters sees a display wrong by as much as its filters are not those of the eye, and by how much
 * depends on the shape of the light that it looks at. A meter that says how it sees each wavelength (the i1Display Pro
 * and its kin) is put right with the spectra of the display, and does not need them to be those of that very one: what
 * matters is whether its red is a wide hump, a hump of 30 nm or five lines. tools/regress/hades-meter/lights_check.py
 * says by how much the readings are better with these than without, over displays and meters that differ from them.
 *
 * What is published, and what these are made of (each lobe: where its top is, its width at half its height on each
 * side, its height; each filter: where it opens and closes, how sharply, and what leaks):
 *   - LCD: blue LEDs of 448 to 450 nm, 20 nm wide, and what makes green and red of their blue: a yellow phosphor of more
 *     than 100 nm (YAG); a green one of 55 nm and a red one of five lines of 2 nm (KSF); or quantum dots of 20 to 30 nm.
 *     Chen, Lee, Lin, Chen and Wu, "Liquid crystal display and organic light-emitting diode display: present status and
 *     future perspectives", Light: Science & Applications 7, 17168 (2018), table 2, CC BY 4.0,
 *     https://doi.org/10.1038/lsa.2017.168
 *   - the lasers of BT.2020 (630, 532 and 467 nm: Recommendation ITU-R BT.2020), and those that projectors have, some
 *     nanometres from them;
 *   - mercury's lines in the lamp of a projector: 436, 546 and 578 nm;
 *   - OLED with a white pixel, and QD-OLED: blue of about 460 nm, and the widths of quantum dots without cadmium (40 to
 *     50 nm the ones of the article above, a little less in displays); their filters and their exact places are chosen
 *     here so that their primaries come out where the displays' are (within 0.02 in x and y).
 */
#include "correction.h"

#include <math.h>
#include <string.h>

const struct known_light KNOWN_LIGHTS[] = {
    {"lcd", "LCD, white LED"},
    {"lcd-wide", "LCD, wide gamut (KSF phosphor)"},
    {"lcd-qd", "LCD, quantum dots"},
    {"oled", "OLED with a white pixel (WOLED)"},
    {"qd-oled", "QD-OLED"},
    {"laser", "Projector, three lasers"},
    {"laser-phosphor", "Projector, blue laser and phosphor"},
    {"lamp", "Projector, lamp"},
};
const int KNOWN_LIGHTS_COUNT = sizeof KNOWN_LIGHTS / sizeof KNOWN_LIGHTS[0];

struct lobe
{
  double top, left, right, height; /* nm, nm, nm; (0 high: no more of them) */
};
struct filter
{
  double opens, opening, closes, closing, leaks; /* (0: it does not) */
};
struct light
{
  struct lobe lobes[9]; /* of what is behind the three filters */
  struct filter filters[3];
  bool lasers; /* its narrow lobes are of lasers: from one display to another they are some nm away, and a phosphor's not */
};

#define KSF_RED {609, 2.5, 2.5, .09}, {613.5, 2.5, 2.5, .315}, {630.5, 2.5, 2.5, .9}, {634.5, 2.5, 2.5, .495}, {647.5, 2.5, 2.5, .225}

static const struct light LIGHTS[] = {
    {{{450, 20, 20, 1}, {550, 90, 130, .42}}, {{590, 8, 0, 0, .004}, {495, 10, 588, 9, .02}, {0, 0, 505, 12, .03}}, false},
    {{{448, 20, 20, 1}, {540, 55, 55, .36}, KSF_RED}, {{592, 6, 0, 0, .006}, {498, 8, 590, 8, .012}, {0, 0, 508, 11, .02}}, false},
    {{{450, 20, 20, 1}, {533, 32, 34, .45}, {632, 28, 30, .55}},
     {{592, 6, 0, 0, .008}, {498, 8, 590, 8, .015}, {0, 0, 508, 11, .03}}, false},
    {{{459, 18, 30, 1}, {530, 40, 45, .46}, {562, 40, 50, .42}, {622, 35, 55, .6}},
     {{604, 5, 0, 0, .004}, {503, 8, 569, 7, .004}, {0, 0, 496, 9, .012}}, false},
    {{{458, 18, 24, 1}, {534, 36, 40, .5}, {633, 34, 38, .6}},
     {{585, 5, 0, 0, .008}, {495, 5, 585, 5, .008}, {0, 0, 495, 5, .008}}, false},
    {{{465, 2, 2, 1}, {525, 2.5, 2.5, .8}, {638, 2, 2, 1.2}}, {{580, 5, 0, 0, 0}, {495, 5, 580, 5, 0}, {0, 0, 495, 5, 0}}, true},
    {{{455, 2.5, 2.5, 2.5}, {550, 75, 110, .5}}, {{596, 4, 0, 0, .004}, {503, 5, 588, 5, .004}, {0, 0, 492, 6, .01}}, true},
    {{{436, 4, 4, 1}, {546, 5, 5, 1}, {578, 5, 5, .6}, {560, 200, 200, .2}, {620, 120, 120, .12}},
     {{596, 4, 0, 0, .004}, {500, 5, 572, 5, .004}, {0, 0, 492, 6, .01}}, false},
};
_Static_assert(sizeof LIGHTS / sizeof LIGHTS[0] == sizeof KNOWN_LIGHTS / sizeof KNOWN_LIGHTS[0], "a light for each name");

/* How many nm away the lobes of another display of the same kind are, in turns: 4 for half of them, one way or the other */
static const double MOVES[KNOWN_LIGHT_MOVES][3] = {{0, 0, 0},   {4, 4, 4},   {-4, -4, -4}, {4, -4, 4},  {-4, 4, -4},
                                                   {4, 4, -4}, {-4, -4, 4}, {4, -4, -4},  {-4, 4, 4}};

static double source(const struct light* light, double nm, const double moves[3])
{
  double sum = 0.0;
  for (size_t i = 0; i < sizeof light->lobes / sizeof light->lobes[0] && light->lobes[i].height > 0.0; ++i)
  {
    const struct lobe* l = &light->lobes[i];
    const double top = l->top + (l->left > 10.0 || light->lasers ? moves[i % 3] : 0.0);
    const double away = (nm - top) / (nm < top ? l->left : l->right);
    sum += l->height * exp2(-4.0 * away * away);
  }
  return sum;
}

static double through(const struct filter* f, double nm)
{
  double open = 1.0;
  if (f->opens > 0.0)
    open *= 1.0 / (1.0 + exp((f->opens - nm) / f->opening));
  if (f->closes > 0.0)
    open *= 1.0 / (1.0 + exp((nm - f->closes) / f->closing));
  return f->leaks + (1.0 - f->leaks) * open;
}

void known_light_spectra(int which, int move, xspect out[KNOWN_LIGHT_SPECTRA])
{
  const struct light* light = &LIGHTS[which];
  memset(out, 0, KNOWN_LIGHT_SPECTRA * sizeof *out);
  for (int c = 0; c < KNOWN_LIGHT_SPECTRA; ++c)
    XSPECT_SET_INFO(&out[c], 351, 380.0, 730.0, 1.0);
  for (int i = 0; i < 351; ++i)
  {
    const double nm = 380.0 + i, all = source(light, nm, MOVES[move]);
    for (int c = 0; c < 3; ++c)
    {
      out[c].spec[i] = all * through(&light->filters[c], nm);
      out[3].spec[i] += out[c].spec[i];
    }
  }
}
