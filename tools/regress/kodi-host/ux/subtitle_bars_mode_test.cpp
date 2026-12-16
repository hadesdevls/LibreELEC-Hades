/*
 *  Copyright (C) 2026 Hades
 *  This file is part of LibreELEC Hades. It is not in Kodi as Team Kodi publishes it.
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  See LICENSES/README.md for more information.
 */

// subtitle_bars_mode_test: "Subtitles in films with black bars" (subtitles.hadesbars, KODI::SUBTITLES::BARS::Mode of
// VideoRenderers/SubtitleBars.h; issue #40), one setting for the two booleans of 1.3.2 and before, and its own margin
// from the bars (subtitles.hadesbarsmargin): what a settings file of 1.3.2 becomes when it is loaded, with the two
// take-overs of Settings.cpp (HadesTakeOvers(), settings/SettingTakeOver.h) in either order; what a file of 2.0 stays;
// the booleans kept for earlier builds while Kodi runs; and that the margin places subtitles where the vertical margin
// placed them for the same value (TextMarginOf(), PictureMarginOf()), so that the value that the first start takes
// from the vertical margin moves nothing. Prints PASSED last.

#include "cores/VideoPlayer/VideoRenderers/SubtitleBars.h"
#include "settings/SettingTakeOver.h"

#include <cstdio>

namespace B = KODI::SUBTITLES::BARS;
namespace H = KODI::SETTINGS::HADES;

namespace
{
int g_fails = 0;

void Check(bool ok, const char* what)
{
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++g_fails;
}

// the setting and the two booleans in a settings file
struct State
{
  int mode = 0; // subtitles.hadesbars (0 where the file has none: its default)
  bool inBars = false; // subtitles.hadesinbars
  bool inPicture = false; // subtitles.hadesinpicture
};

// the file loaded: the two take-overs of HadesTakeOvers(), in its order (the bar first) or the other one
State Load(State s, bool pictureFirst)
{
  const auto bar = [&s]
  {
    const H::TakeOver t = H::Migrate(s.mode, 0, s.inBars, B::InBarFromOld, B::InBarToOld);
    s.mode = t.mode;
    s.inBars = t.old;
  };
  const auto picture = [&s]
  {
    const H::TakeOver t = H::Migrate(s.mode, 0, s.inPicture, B::InPictureFromOld, B::InPictureToOld);
    s.mode = t.mode;
    s.inPicture = t.old;
  };
  if (pictureFirst)
  {
    picture();
    bar();
  }
  else
  {
    bar();
    picture();
  }
  return s;
}

// the booleans are what the setting says (as CHadesTakeOverSync keeps them while Kodi runs)
bool Agrees(const State& s)
{
  return s.inBars == (B::ModeOf(s.mode) == B::Mode::IN_BAR) &&
         s.inPicture == (B::ModeOf(s.mode) == B::Mode::IN_PICTURE);
}

bool Is(const State& s, B::Mode mode)
{
  return B::ModeOf(s.mode) == mode && s.mode == static_cast<int>(mode) && Agrees(s);
}
} // namespace

int main()
{
  for (const bool pictureFirst : {false, true})
  {
    std::printf("-- the take-overs %s\n", pictureFirst ? "in the other order" : "in the order of Settings.cpp");
    // a file of 1.3.2 or before: the booleans, no setting
    Check(Is(Load({0, false, false}, pictureFirst), B::Mode::POSITION),
          "1.3.2, both off: where Position on screen puts them");
    Check(Is(Load({0, true, false}, pictureFirst), B::Mode::IN_BAR),
          "1.3.2, Subtitles in the black bars on: in the black bar under the picture");
    Check(Is(Load({0, false, true}, pictureFirst), B::Mode::IN_PICTURE),
          "1.3.2, Subtitles inside the picture on: inside the picture, next to the bars");
    // both on (the settings never let it be; a file written by hand): one of them, and the booleans agree with it
    const State both = Load({0, true, true}, pictureFirst);
    Check(both.mode != 0 && Agrees(both), "1.3.2, both on (by hand): one of the two, the booleans agree");
    // a file of 2.0: the setting stays what the user chose, whatever the booleans
    Check(Is(Load({2, false, true}, pictureFirst), B::Mode::IN_PICTURE), "2.0, inside the picture: stays");
    Check(Is(Load({1, true, false}, pictureFirst), B::Mode::IN_BAR), "2.0, in the bar: stays");
    Check(Is(Load({0, false, false}, pictureFirst), B::Mode::POSITION), "2.0, set back to the default: stays");
    Check(Is(Load({2, true, false}, pictureFirst), B::Mode::IN_PICTURE),
          "2.0 inside the picture, booleans out of step: the setting holds, the booleans follow it");
  }
  // the booleans for earlier builds, while Kodi runs (CHadesTakeOverSync: each is toOld() of the setting)
  Check(!B::InBarToOld(0) && !B::InPictureToOld(0), "where Position on screen puts them: both booleans off");
  Check(B::InBarToOld(1) && !B::InPictureToOld(1), "in the bar: Subtitles in the black bars on, the other off");
  Check(!B::InBarToOld(2) && B::InPictureToOld(2), "inside the picture: Subtitles inside the picture on, the other off");
  Check(B::ModeOf(-1) == B::Mode::POSITION && B::ModeOf(3) == B::Mode::POSITION &&
            B::ModeOf(99) == B::Mode::POSITION,
        "a value the setting does not have: where Position on screen puts them (nothing moves)");

  // the margin: for every value of the slider (0 to 50 %, by 0.05) and the heights of a screen, the same place as the
  // vertical margin of the same value gave in 1.3.2: text as libass leaves the margin of its style (whole rows of the
  // viewport of the style, 1080 high, in a frame 720 high), pictures by whole rows of the screen
  int textOff = 0, pictureOff = 0;
  for (int step = 0; step <= 1000; ++step)
  {
    const float perc = static_cast<float>(step) * 0.05f;
    const int style = static_cast<int>(1080.0 / 100 * static_cast<double>(perc));
    for (const float frame : {720.0f, 1080.0f, 1440.0f, 2160.0f})
    {
      textOff += B::TextMarginOf(1080.0, static_cast<double>(perc), frame) !=
                 static_cast<float>(style) / 720.0f * frame;
      pictureOff += B::PictureMarginOf(perc, frame) != static_cast<float>(static_cast<int>(frame / 100 * perc));
    }
  }
  Check(textOff == 0, "text: the margin from the bars places it as the vertical margin of the same value did");
  Check(pictureOff == 0, "picture subtitles: the same");

  // inside the picture (PlaceAbove()): a 2.39:1 film in a 3840x2160 picture on a 2160 screen, its bar under the picture
  // 278 rows: a lower margin brings the block closer to the bar, by the difference of the margins, and never into it
  const B::Rect source{0, 0, 3840, 2160}, dest{0, 0, 3840, 2160}, view{0, 0, 3840, 2160};
  B::Bar bar;
  bar.rows = 278;
  bar.height = 2160;
  const float gap = B::GapOf(2160.0f);
  const float need = 200.0f;
  const B::Place usual = B::PlaceAbove(source, dest, view, bar, need, B::PictureMarginOf(4.95f, 2160.0f), gap);
  const B::Place close = B::PlaceAbove(source, dest, view, bar, need, B::PictureMarginOf(1.0f, 2160.0f), gap);
  const B::Place none = B::PlaceAbove(source, dest, view, bar, need, B::PictureMarginOf(0.0f, 2160.0f), gap);
  Check(usual.above && close.above && none.above && usual.pictureBottom == 1882.0f,
        "inside the picture: placed above the bar at every margin");
  Check(close.blockBottom - usual.blockBottom ==
            B::PictureMarginOf(4.95f, 2160.0f) - B::PictureMarginOf(1.0f, 2160.0f),
        "a margin of 1 % sits closer to the bar than 4.95 %, by the difference of the two");
  Check(none.blockBottom == none.pictureBottom - gap, "a margin of 0: just above the bar, never into it");

  std::printf("%s\n", g_fails ? "FAILED" : "PASSED");
  return g_fails ? 1 : 0;
}
