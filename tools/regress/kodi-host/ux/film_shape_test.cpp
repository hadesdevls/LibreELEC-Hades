// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// film_shape_test.cpp (3.1): the shape of the film without the black bars that are in its pictures, its logic without
// Kodi (xbmc/cores/VideoPlayer/VideoRenderers/FilmShape.h): the metadata first, where they leave bars and nothing that
// was measured says otherwise, and metadata of zeros never the shape by themselves; then what was measured, at the top
// and at the bottom and at both sides; else not known yet, and never the shape of the whole frame instead. A dark scene
// proves nothing. The two eyes of a 3D film; the ratio as it was seen, not rounded to the name of a format; and since
// when a shape is that one, for what happens in a film.
// Prints a line per failed check and ALL PASSED: n of n or FAILED: n of n last.
#include "cores/VideoPlayer/VideoRenderers/FilmShape.h"
#include "utils/PlaybackLedger.h"

#include <cmath>
#include <cstdio>
#include <string>

using namespace KODI::FILM_SHAPE;
using KODI::SUBTITLES::BARS::Measure;

namespace
{
int g_failed = 0, g_run = 0;
void Check(bool ok, const char* what)
{
  ++g_run;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAILED: %s\n", what);
  }
}

constexpr double WIDE = 16.0 / 9.0;

//! of a lit picture of so many rows (or columns), with a bar of black ones
Measure Lit(int height, int black)
{
  Measure m;
  m.height = height;
  m.black = m.across = m.lit = black;
  m.edge = true;
  m.fillsEdge = black == 0;
  return m;
}

//! ... and of a scene in the dark, of which only a part further in is seen
Measure Dark(int height, int black)
{
  Measure m = Lit(height, black);
  m.edge = m.fillsEdge = false;
  return m;
}

struct Film
{
  CFilmShape shape;
  double now = 100.0;
  int height, width;
  std::optional<Bars> told;

  explicit Film(int w = 3840, int h = 2160, double ratio = WIDE, Eyes eyes = Eyes::ONE) : height(h), width(w)
  {
    shape.Look(true);
    shape.Picture(1, w, h, ratio, eyes);
    shape.Sees(true);
  }
  //! seconds of pictures whose bars are measured one second for the rows and the other for the sides
  void Run(double seconds, int top, int bottom, int left = 0, int right = 0, bool dark = false)
  {
    const auto measure = dark ? Dark : Lit;
    for (double t = 0; t < seconds; t += 1.0)
    {
      shape.Told(told, now);
      shape.Measured(measure(height, top), measure(height, bottom), now);
      now += 0.5;
      shape.Told(told, now);
      int from = 0, rows = 0;
      if (shape.Sides(from, rows))
        shape.MeasuredSides(measure(width, left), measure(width, right), now);
      now += 0.5;
    }
  }
  void Only(double seconds)
  {
    for (double t = 0; t < seconds; t += 0.5, now += 0.5)
      shape.Told(told, now);
  }
  bool Is(From from, int w, int h) const
  {
    const Shape s = shape.Now();
    return s.from == from && s.width == w && s.height == h;
  }
  double Live(double* since = nullptr) const
  {
    double at = 0.0;
    const double ratio = shape.Live(now, at);
    if (since)
      *since = at;
    return ratio;
  }
};

void MeasuredTests()
{
  {
    Film f;
    Check(f.shape.Now().from == From::NOT_YET && Text(f.shape.Now()).empty(), "nothing was measured: not known yet");
    f.Run(6, 276, 276);
    Check(f.Is(From::MEASURED, 3840, 1608), "a film of 2.39:1 with bars in its pictures, and nothing in its metadata");
    Check(Text(f.shape.Now()) == "3840x1608 (2.39:1)", "its size and its ratio, as they are seen");
    f.shape.Look(false);
    Check(f.Is(From::MEASURED, 3840, 1608), "it is still its shape when nobody looks");
    f.shape.Look(true);
    f.Run(60, 700, 700, 900, 900, true);
    Check(f.Is(From::MEASURED, 3840, 1608), "a dark scene proves nothing");
    f.Run(30, 276, 276, 700, 700, true);
    Check(f.Is(From::MEASURED, 3840, 1608), "nor one that is lit in the middle alone");
    f.Run(6, 0, 0);
    Check(f.Is(From::MEASURED, 3840, 2160), "a scene that fills the frame, at once");
    f.Run(1, 276, 276);
    Check(f.Is(From::MEASURED, 3840, 2160), "bars are believed once they stay");
    f.Run(6, 276, 276);
    Check(f.Is(From::MEASURED, 3840, 1608), "and then they are");
    f.shape.Picture(2, 3840, 2160, WIDE, Eyes::ONE);
    f.shape.Sees(true);
    Check(f.shape.Now().from == From::NOT_YET, "another video begins again");
  }
  {
    Film f(1920, 1080);
    f.Run(2, 136, 138);
    f.Run(1, 138, 136);
    for (int i = 0; i < 8; ++i)
      f.Run(1, i % 4 ? 138 : 136, i % 3 ? 138 : 140);
    Check(f.Is(From::MEASURED, 1920, 804), "a row more or less in some of them: what most of them say");
    Film sides(1920, 1080);
    for (int i = 0; i < 40; ++i)
      sides.Run(1, 0, 0, i % 5 ? 240 : 238, 240);
    Check(sides.Is(From::MEASURED, 1440, 1080), "at the sides too");
  }
  {
    Film f;
    f.shape.Look(false);
    Check(f.shape.Now().from == From::NOTHING, "nobody looks: nothing is said, not even that it is being looked at");
    f.shape.Look(true);
    f.shape.Sees(false);
    Check(f.shape.Now().from == From::NOTHING, "where it cannot be measured it is not promised");
  }
  {
    Film f;
    f.Run(20, 400, 400, 0, 0, true);
    Check(f.shape.Now().from == From::NOT_YET, "a film that begins in the dark is not known yet, and not of the frame");
  }
  {
    Film f;
    f.Run(10, 41, 41);
    Check(f.Is(From::MEASURED, 3840, 2078) && RatioText(f.shape.Now().ratio) == "1.85:1", "the narrow bars of 1.85:1");
    Film other;
    other.Run(10, 276, 200);
    Check(other.Is(From::MEASURED, 3840, 1684), "bars that are not the same above and below");
    Check(RatioText(other.shape.Now().ratio) == "2.28:1", "its ratio is what is seen, and not the name of a format");
  }
}

void SidesTests()
{
  {
    Film f(1920, 1080);
    f.Run(5, 0, 0, 240, 240);
    Check(f.shape.Now().from == From::NOT_YET, "bars at the sides take their time, and it is not the whole frame meanwhile");
    f.Run(15, 0, 0, 240, 240);
    Check(f.Is(From::MEASURED, 1440, 1080) && RatioText(f.shape.Now().ratio) == "1.33:1", "4:3 in a frame of 16:9");
    f.Run(20, 0, 0, 240, 500, true);
    Check(f.Is(From::MEASURED, 1440, 1080), "in the dark it stays");
    f.Run(2, 0, 0);
    Check(f.Is(From::MEASURED, 1920, 1080), "and its end is seen at once");
  }
  {
    Film f(1920, 1080);
    f.Run(5, 0, 0);
    f.Run(30, 0, 0, 240, 700);
    Check(f.Is(From::MEASURED, 1920, 1080), "a doorway is not in the middle: no bars");
    for (int i = 0; i < 20; ++i)
      f.Run(1, 0, 0, 200 + 40 * (i % 3), 200 + 40 * (i % 3));
    Check(f.Is(From::MEASURED, 1920, 1080), "nor what moves");
    f.Run(4, 0, 0, 300, 300);
    f.Run(4, 0, 0);
    f.Run(5, 0, 0, 300, 300);
    Check(f.Is(From::MEASURED, 1920, 1080), "nor what does not last");
  }
  {
    Film f(1920, 1080);
    f.Run(20, 138, 138, 240, 240);
    Check(f.Is(From::MEASURED, 1440, 804), "bars all around");
    int from = 0, rows = 0;
    Check(f.shape.Sides(from, rows) && from == 138 && rows == 804, "its sides are looked at where there is film");
  }
}

void MetadataTests()
{
  {
    Film f;
    f.shape.Look(false);
    f.told = Bars{0, 0, 276, 276};
    f.Only(1);
    Check(f.Is(From::METADATA, 3840, 1608), "its own metadata say it, whether somebody looks or not");
    f.shape.Look(true);
    f.Run(5, 276, 276);
    Check(f.Is(From::METADATA, 3840, 1608), "and what is measured bears it out");
    f.Run(20, 500, 500, 600, 600, true);
    Check(f.Is(From::METADATA, 3840, 1608), "the dark says nothing against them");
    f.told = Bars{};
    f.Only(1);
    Check(f.Is(From::METADATA, 3840, 2160), "they have said bars, and now they say none: the picture opens");
    f.Run(4, 0, 0);
    Check(f.Is(From::METADATA, 3840, 2160), "as it is seen");
    f.told = Bars{0, 0, 276, 276};
    f.Only(1);
    Check(f.Is(From::METADATA, 3840, 1608), "and it closes again");
    f.told = Bars{480, 480, 0, 0};
    f.Only(1);
    Check(f.Is(From::METADATA, 2880, 2160), "those at its sides too, that it had not when it was measured");
    f.Run(2, 0, 0);
    Check(f.Is(From::MEASURED, 3840, 2160), "until there is picture in them");
  }
  {
    Film f;
    f.told = Bars{};
    f.Only(20);
    Check(f.shape.Now().from == From::NOT_YET, "zeros say nothing by themselves: many encodes have them, whatever is in them");
    f.Run(6, 276, 276);
    Check(f.Is(From::MEASURED, 3840, 1608), "and the bars that are seen are the shape");
  }
  {
    Film f;
    f.told = Bars{0, 0, 276, 276};
    f.Run(4, 0, 0);
    Check(f.Is(From::MEASURED, 3840, 2160), "metadata with bars where there is picture are not believed");
    f.told = Bars{};
    f.Only(1);
    Check(f.shape.Now().from != From::METADATA, "nor is what they say afterwards of no bars");
    f.told = std::nullopt;
    f.Run(6, 100, 100);
    Check(f.Is(From::MEASURED, 3840, 1960), "what is measured is");
  }
  {
    Film f;
    f.told = Bars{0, 0, 276, 276};
    f.Only(1);
    f.told = Bars{};
    f.Only(1);
    f.Run(6, 276, 276);
    Check(f.Is(From::MEASURED, 3840, 1608), "no bars, they say, and there are: what is seen");
  }
  {
    Film f;
    f.told = Bars{0, 0, 1200, 1200};
    f.Only(1);
    Check(f.shape.Now().from == From::NOT_YET, "bars that leave no picture are of nothing");
  }
}

void EyesTests()
{
  Film half(1920, 1080, WIDE, Eyes::BESIDE);
  half.Run(5, 138, 138);
  Check(half.Is(From::MEASURED, 960, 804) && RatioText(half.shape.Now().ratio) == "2.39:1",
        "two eyes beside each other, each as wide as the screen once it is shown");
  int from = 0, rows = 0;
  Check(!half.shape.Sides(from, rows), "what is between them is no bar at a side");
  Film full(3840, 1080, 2 * WIDE, Eyes::BESIDE);
  full.Run(5, 138, 138);
  Check(full.Is(From::MEASURED, 1920, 804) && RatioText(full.shape.Now().ratio) == "2.39:1", "with all their columns too");
  Film above(1920, 2160, WIDE / 2, Eyes::ABOVE);
  above.told = Bars{0, 0, 138, 138};
  above.Only(1);
  Check(above.Is(From::METADATA, 1920, 804) && RatioText(above.shape.Now().ratio) == "2.39:1", "and one above the other");
  Film narrow(1440, 1080, WIDE);
  narrow.Run(5, 138, 138);
  Check(narrow.Is(From::MEASURED, 1440, 804) && RatioText(narrow.shape.Now().ratio) == "2.39:1",
        "samples that are not square: the ratio is that of what is shown");
  Film turned(1920, 1080, 0.0);
  turned.Run(5, 138, 138);
  Check(turned.shape.Now().from == From::NOTHING && turned.Live() == 0.0, "a picture whose ratio nobody knows has no shape");
}

void LiveTests()
{
  Film f(1920, 1080);
  f.Run(20, 138, 138);
  double since = 0.0;
  Check(RatioText(f.Live(&since)) == "2.39:1" && since <= 102.0, "the shape now, and since when: before it was believed");
  const double opens = f.now;
  f.Run(4, 0, 0);
  Check(RatioText(f.Live(&since)) == "1.78:1" && std::abs(since - opens) < 1.5, "the picture opens");
  const double closes = f.now;
  f.Run(8, 138, 138);
  Check(RatioText(f.Live(&since)) == "2.39:1" && std::abs(since - closes) < 1.5,
        "and closes, at the time that it was first seen and not when it was believed");
  f.now += 5.0;
  Check(f.Live() == 0.0 && f.Is(From::MEASURED, 1920, 804), "nobody has looked for a while: nothing is said of now");
  const double sides = f.now;
  f.Run(6, 0, 0, 240, 240);
  Check(f.Live() < 0.0, "what may be bars at its sides is being found out");
  f.Run(10, 0, 0, 240, 240);
  Check(RatioText(f.Live(&since)) == "1.33:1" && std::abs(since - sides) < 2.5, "and they are, from when they were first seen");
  Film told;
  told.told = Bars{0, 0, 276, 276};
  told.Only(5);
  const double at = told.now;
  told.told = Bars{0, 0, 60, 60};
  told.Only(5);
  Check(RatioText(told.Live(&since)) == "1.88:1" && since == at, "metadata say it to the picture");
}

//! From what is measured to the lines that are told, twice a second, as the window system does
void ToldTests()
{
  Film f(1920, 1080);
  KODI::UTILS::LEDGER::CShapes shapes;
  const double began = f.now;
  const auto plays = [&](int seconds, int top, int left, bool dark = false)
  {
    for (int i = 0; i < seconds; ++i)
    {
      f.Run(1, top, top, left, left, dark);
      KODI::UTILS::LEDGER::Shaped now;
      now.now = f.now;
      now.film = static_cast<int64_t>((f.now - began) * 1000.0);
      now.video = 1;
      now.ratio = f.Live(&now.since);
      shapes.Take(now);
    }
  };
  plays(24, 138, 0);
  plays(16, 35, 0);
  plays(20, 138, 0);
  plays(12, 400, 0, true);
  plays(14, 0, 0);
  plays(60, 138, 0);
  plays(24, 0, 240);
  plays(40, 138, 0);
  std::string lines;
  bool timely = true;
  const int ends[] = {24, 40, 72, 86, 146, 170};
  for (const auto& entry : shapes.Entries())
  {
    const size_t at = &entry - shapes.Entries().data();
    timely = timely && at < std::size(ends) && std::abs(static_cast<double>(entry.film) / 1000.0 - ends[at]) <= 3.0;
    lines += std::to_string(entry.count) + "@" + std::to_string(entry.film / 1000) + " ";
  }
  const bool all = shapes.Entries().size() == std::size(ends) && shapes.Entries()[0].count == 190 && shapes.Entries()[1].count == 239 &&
                   shapes.Entries()[2].count == 178 && shapes.Entries()[3].count == 239 && shapes.Entries()[4].count == 133 &&
                   shapes.Entries()[5].count == 239;
  if (!all || !timely)
    std::printf("  told: %s\n", lines.c_str());
  Check(all, "a film that changes six times: each one is told, and a dark scene is none");
  Check(timely, "... each with the time that it began");
}
} // namespace

int main()
{
  MeasuredTests();
  SidesTests();
  MetadataTests();
  EyesTests();
  LiveTests();
  ToldTests();
  if (g_failed)
    std::printf("FAILED: %d of %d\n", g_failed, g_run);
  else
    std::printf("ALL PASSED: %d of %d\n", g_run, g_run);
  return g_failed ? 1 : 0;
}
