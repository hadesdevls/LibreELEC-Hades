// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY (nothing of this goes into an image): when the bars measured in a film without an active
// area go to the display (dvbridge_filmarea.h, videoscreen.hadesdvl5form at 5), with the decision of what is a bar
// (dvbridge_darkbars.h), as Kodi runs the two: films made here of 24 pictures a second, each picture given its area
// before it is drawn, the ones that are asked for measured (by hand: which bands of a row and of a column are lit) and
// their answer back two pictures later.
// Prints "ok:"/"FAIL:" lines and "PASSED|FAILED: <n> failed". Usage: filmarea_test
#include <stdio.h>

#include "dvbridge_filmarea.h"

#define BW 1920
#define BH 1080
#define FPS 24
#define LATE 2

static int g_failures, g_checks;
static void Check(int ok, const char* what)
{
  ++g_checks;
  printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  g_failures += !ok;
}

enum kind
{
  SCOPE, // 2.39:1: bars of 276 rows
  FULL, // the whole frame
  TALLER, // 1.90:1: bars of 68 rows
  DARK, // a dark scene of the film: a lamp
  LINE, // the film with a line of text in its lower bar
  BLACK,
};
static float g_rows[BH * DVBRIDGE_MEASURED_BANDS * 4], g_columns[BW * DVBRIDGE_MEASURED_COLUMN_BANDS];
static struct dvbridge_measured_raw Raw(enum kind kind)
{
  const int bar = kind == FULL ? 0 : kind == TALLER ? 34 : 138;
  for (int r = 0; r < BH; ++r)
    for (int b = 0; b < DVBRIDGE_MEASURED_BANDS; ++b)
    {
      int lit = kind != BLACK && r >= bar && r < BH - bar && (kind != DARK || (r > 500 && r < 560 && b == 7));
      lit = lit || (kind == LINE && r > 980 && r < 1000 && b >= 5 && b < 11);
      g_rows[(r * DVBRIDGE_MEASURED_BANDS + b) * 4 + 3] = lit ? 0.5f : 0.001f;
    }
  for (int c = 0; c < BW; ++c)
    for (int b = 0; b < DVBRIDGE_MEASURED_COLUMN_BANDS; ++b)
      g_columns[c * DVBRIDGE_MEASURED_COLUMN_BANDS + b] =
          kind != BLACK && (kind != DARK || (c > 900 && c < 960 && b == 4)) ? 0.5f : 0.001f;
  return (struct dvbridge_measured_raw){
      .blocks_w = BW, .blocks_h = BH, .window = {0, BW}, .rows = g_rows, .columns = g_columns};
}

// what is shown, a picture at a time
struct player
{
  struct dvbridge_filmarea area;
  struct dvbridge_darkbars bars;
  unsigned video;
  unsigned out[4];
  int measured, changes;
  double changed; // the time of the last change
  struct
  {
    int left;
    double t;
    enum kind kind;
  } queue[8];
};
static int Whole(const struct player* p) { return !p->out[0] && !p->out[1] && !p->out[2] && !p->out[3]; }
static int Are(const struct player* p, unsigned rows) { return !p->out[0] && !p->out[1] && p->out[2] == rows && p->out[3] == rows; }
static void Show(struct player* p, double t, enum kind kind, bool cut)
{
  // what the GPU has finished
  for (int i = 0; i < 8; ++i)
    if (p->queue[i].left && !--p->queue[i].left)
    {
      const struct dvbridge_measured_raw raw = Raw(p->queue[i].kind);
      dvbridge_darkbars_result(&p->bars, &raw, p->queue[i].t);
    }
  unsigned measured[4];
  dvbridge_darkbars_now(&p->bars, p->video, measured);
  if (dvbridge_filmarea_next(&p->area, p->video, t, cut, measured, p->out))
  {
    ++p->changes;
    p->changed = t;
  }
  dvbridge_darkbars_video(&p->bars, p->video);
  if (!dvbridge_filmarea_wanted(&p->area, &p->bars, t, cut))
    return;
  dvbridge_darkbars_asked(&p->bars, t);
  dvbridge_filmarea_asked(&p->area);
  ++p->measured;
  for (int i = 0; i < 8; ++i)
    if (!p->queue[i].left)
    {
      p->queue[i].left = LATE;
      p->queue[i].t = t;
      p->queue[i].kind = kind;
      return;
    }
}
static struct player New(unsigned video) { return (struct player){.video = video}; }

int main(void)
{
  char text[240];

  // a film of 2.39:1 with a cut every 5 s, ten minutes of it, some of its scenes dark or with a line of text
  struct player p = New(1);
  int early = 0, wrong = 0;
  double first = -1;
  for (int i = 0; i < 600 * FPS; ++i)
  {
    const double t = i / (double)FPS;
    const int scene = i / (5 * FPS);
    Show(&p, t, scene % 7 == 5 ? DARK : scene % 7 == 6 ? LINE : scene % 50 == 49 ? BLACK : SCOPE, i % (5 * FPS) == 0);
    if (first < 0 && !Whole(&p))
      first = t;
    early += first < 0 && i % (5 * FPS) && !Whole(&p);
    wrong += first >= 0 && !Are(&p, 276);
  }
  snprintf(text, sizeof text, "a film of 2.39:1: the whole picture first, its bars from the first cut after they are measured "
           "(%.2f s, want 5), and never another area in ten minutes with dark scenes, text and black (%d changes)", first, p.changes);
  Check(first == 5.0 && p.changes == 1 && !wrong && !early, text);
  snprintf(text, sizeof text, "... and %d of its 14400 pictures measured (want 160 to 176: one a second, then every 5 s)", p.measured);
  Check(p.measured >= 160 && p.measured <= 176, text);

  // the same with no cut marked
  p = New(2);
  first = -1;
  for (int i = 0; i < 120 * FPS; ++i)
  {
    Show(&p, i / (double)FPS, SCOPE, false);
    if (first < 0 && !Whole(&p))
      first = i / (double)FPS;
  }
  snprintf(text, sizeof text, "a film that marks no cuts: its bars after %.2f s (want 32 to 33), once", first);
  Check(first >= 32 && first <= 33 && p.changes == 1 && Are(&p, 276), text);

  // a film without bars
  p = New(3);
  for (int i = 0; i < 600 * FPS; ++i)
    Show(&p, i / (double)FPS, FULL, i % 100 == 0);
  snprintf(text, sizeof text, "a film of the whole frame: never an area, and %d pictures measured in ten minutes (want 76 to 80)", p.measured);
  Check(!p.changes && Whole(&p) && p.measured >= 76 && p.measured <= 80, text);

  // a film that opens to the whole frame in some scenes: two hours, a minute of each, cuts every 2.5 s
  p = New(4);
  double under = 0, longest = 0, now = 0;
  for (int i = 0; i < 7200 * FPS; ++i)
  {
    const bool open = i / (60 * FPS) % 2;
    Show(&p, i / (double)FPS, open ? FULL : SCOPE, i % (5 * FPS / 2) == 0);
    now = open && !Whole(&p) ? now + 1.0 / FPS : 0;
    under += now > 0 ? 1.0 / FPS : 0;
    longest = now > longest ? now : longest;
  }
  snprintf(text, sizeof text, "a film that opens to the whole frame every other minute: %d changes in two hours (want 4 at the most), "
           "the open picture under bars for %.2f s at the longest (want 0.2 at the most) and %.2f s in all", p.changes, longest, under);
  Check(p.changes >= 2 && p.changes <= 4 && longest <= 0.2 && Whole(&p), text);

  // ... at a cut half a second after another, which was measured
  p = New(5);
  for (int i = 0; i < 120 * FPS; ++i)
    Show(&p, i / (double)FPS, SCOPE, i % (5 * FPS) == 0);
  Check(Are(&p, 276), "the bars of a film, before a quick scene");
  p.changed = 0;
  for (int i = 120 * FPS; i < 126 * FPS; ++i)
    Show(&p, i / (double)FPS, i >= 120 * FPS + 12 ? TALLER : SCOPE, i == 120 * FPS || i == 120 * FPS + 12);
  snprintf(text, sizeof text, "a taller scene half a second after a cut: the area is its own %.2f s after it starts (want 0.2 at the most)",
           p.changed - 120.5);
  Check(Are(&p, 68) && p.changed > 120.5 && p.changed - 120.5 <= 0.2, text);
  // ... at a cut a tenth of a second after another
  for (int i = 126 * FPS; i < 132 * FPS; ++i)
    Show(&p, i / (double)FPS, i >= 126 * FPS + 3 ? FULL : TALLER, i == 126 * FPS || i == 126 * FPS + 3);
  snprintf(text, sizeof text, "... an eighth of a second after one: %.2f s (want 0.4 at the most)", p.changed - 126.125);
  Check(Whole(&p) && p.changed > 126.125 && p.changed - 126.125 <= 0.4, text);

  // ... in the middle of a scene, not marked: at the next steady measurement
  p = New(6);
  for (int i = 0; i < 90 * FPS; ++i)
    Show(&p, i / (double)FPS, i >= 80 * FPS ? FULL : SCOPE, i % (4 * FPS) == 0 && i < 76 * FPS);
  snprintf(text, sizeof text, "a scene that opens with no cut marked: %.2f s after it (want 5.2 at the most)", p.changed - 80);
  Check(Whole(&p) && p.changed > 80 && p.changed - 80 <= 5.2, text);

  // a pause: the picture is drawn again and again while its measurement comes back
  p = New(7);
  int i = 0;
  for (; i < 5 * FPS; ++i)
    Show(&p, i / (double)FPS, SCOPE, i == 0);
  const int before = p.changes;
  for (int k = 0; k < 600; ++k)
    Show(&p, (i - 1) / (double)FPS, SCOPE, true);
  Check(Whole(&p) && p.changes == before && !before, "a pause: the picture drawn again has the area that it had, with its cut too");
  Show(&p, i / (double)FPS, SCOPE, true);
  Check(Are(&p, 276), "... and the next one, a cut, the bars measured");
  for (int k = 0; k < 600; ++k)
    Show(&p, i / (double)FPS, SCOPE, true);
  Check(Are(&p, 276) && p.changes == 1, "... kept through another pause");

  // a jump, forward and back
  p = New(8);
  for (i = 0; i < 4 * FPS; ++i)
    Show(&p, i / (double)FPS, SCOPE, i == 0);
  Check(Whole(&p), "bars measured in a scene that goes on: they wait");
  Show(&p, 900.0, SCOPE, false);
  Check(Are(&p, 276), "... and go with the first picture after a jump forward");
  p = New(9);
  for (i = 0; i < 4 * FPS; ++i)
    Show(&p, 500 + i / (double)FPS, SCOPE, i == 0);
  Show(&p, 20.0, SCOPE, false);
  Check(Are(&p, 276), "... or back");
  Show(&p, 20.0 + 1.0 / FPS, SCOPE, false);
  Check(Are(&p, 276) && p.changes == 1, "... and stay");

  // another video
  p.video = 10;
  Show(&p, 20.0 + 1.0 / FPS, SCOPE, true);
  Check(Whole(&p), "another video starts with the whole picture, at the very time of the last one of the video before too");

  // the first picture of a video whose bars are known already (its format changes in the middle of a stream of others)
  const unsigned known[4] = {0, 0, 276, 276};
  struct dvbridge_filmarea a = {0};
  unsigned out[4];
  dvbridge_filmarea_next(&a, 3, 0.0, false, known, out);
  Check(!out[2] && !out[3], "bars known with the first picture wait for its scene to end too");
  // a wait does not outlive the bars that it was for
  const unsigned none[4] = {0};
  for (i = 1; i < 20 * FPS; ++i)
    dvbridge_filmarea_next(&a, 3, i / (double)FPS, false, known, out);
  dvbridge_filmarea_next(&a, 3, 20.0, false, none, out);
  for (i = 1; i < 25 * FPS; ++i)
    dvbridge_filmarea_next(&a, 3, 20 + i / (double)FPS, false, known, out);
  Check(!out[2] && !out[3], "bars that were lost while they waited start their wait again");
  for (; i < 32 * FPS; ++i)
    dvbridge_filmarea_next(&a, 3, 20 + i / (double)FPS, false, known, out);
  Check(out[2] == 276 && out[3] == 276, "... and are sent at the end of it");

  printf("%d checks\n%s: %d failed\n", g_checks, g_failures ? "FAILED" : "PASSED", g_failures);
  return g_failures != 0;
}
