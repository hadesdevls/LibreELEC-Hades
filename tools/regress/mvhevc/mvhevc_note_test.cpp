// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What the player information says of a 3D video of two views (xbmc/utils/HadesPlayerInfo.h, ViewsWord() and
// SummaryInput::secondView): "slow" (the processor did not keep up and the video went back to 2D) is a warning
// whose remedy is the system; "dvipt" (Dolby Vision profile 20 kept to one view) a note with nothing to do; with both
// views shown, a warning of what does not keep up, "draw" (the graphics card), "copy" or "paced" (fewer pictures, at
// even distances), once and not again by the count of the frames; nothing otherwise. The skins show them by the code
// second_view and its argument (strings 54361 and 54362 of Estuary, 66952 to 66954 of Kodi). What a person can do
// here where the graphics card is slow and an upscaler is on (xbmc/utils/PlaybackRemedy.h): turn that off.
// usage: mvhevc_note_test      Prints FAIL lines and "N checks, M failed".
#include "HadesPlayerInfo.h"
#include "PlaybackRemedy.h"

#include <cstdio>

using namespace KODI::UTILS::PLAYERINFO;

static int checks = 0, failed = 0;
#define CHECK(cond, what) \
  do \
  { \
    ++checks; \
    if (!(cond)) \
    { \
      ++failed; \
      std::printf("FAIL: %s\n", what); \
    } \
  } while (0)

static SummaryInput Playing(const std::string& secondView)
{
  SummaryInput in;
  in.video = true;
  in.source = "sdr";
  in.signal = "sdr";
  in.secondView = secondView;
  return in;
}

int main()
{
  {
    const Summary s = Decide(Playing("slow"));
    CHECK(s.state == Severity::WARN && s.code == "second_view" && s.arg == "slow" && s.todo == "system",
          "back to 2D, the processor too slow: a warning, the system to change");
  }
  {
    const Summary s = Decide(Playing("dvipt"));
    CHECK(s.state == Severity::NOTE && s.code == "second_view" && s.arg == "dvipt" && s.todo.empty(),
          "Dolby Vision profile 20 kept to one view: a note, nothing to do");
  }
  {
    const Summary s = Decide(Playing(""));
    CHECK(s.state == Severity::OK && s.code == "ok", "a 2D video: nothing said");
    const Summary t = Decide(Playing("other"));
    CHECK(t.code != "second_view", "an unknown reason is not said");
  }
  {
    // a warning of the picture comes first; the second view is one more thing to say
    SummaryInput in = Playing("slow");
    in.stepLevel = 1;
    const Summary s = Decide(in);
    CHECK(s.code == "step_down" && s.more == 1, "the step-down first, the second view counted");
    SummaryInput n = Playing("dvipt");
    n.source = "dolbyvision";
    n.dvState = "hdr10";
    n.signal = "pq";
    const Summary d = Decide(n);
    CHECK(d.code == "dv_not_native" && d.more == 1, "Dolby Vision as HDR10 first, the one view counted");
  }
  // both views are shown, and something does not keep up
  CHECK(ViewsWord("", "", 1).empty() && ViewsWord("", "draw", 1) == "draw" && ViewsWord("", "copy", 1) == "copy",
        "what holds the views back");
  CHECK(ViewsWord("", "draw", 2) == "paced" && ViewsWord("", "", 3) == "paced", "fewer pictures: said before what for");
  CHECK(ViewsWord("slow", "draw", 2) == "slow" && ViewsWord("dvipt", "", 1) == "dvipt",
        "a second view that is not shown comes first");
  for (const char* word : {"draw", "copy", "paced"})
  {
    SummaryInput in = Playing(word);
    Summary s = Decide(in);
    CHECK(s.state == Severity::WARN && s.code == "second_view" && s.arg == word && s.todo == "system" && s.more == 0,
          "both views, and what does not keep up: a warning");
    in.lostSustained = true;
    in.skipped = 40;
    in.dropped = 3;
    in.gpuBusy = 99;
    s = Decide(in);
    CHECK(s.code == "second_view" && s.arg == word && s.more == 0, "the frames that it costs, said a second time");
    using namespace KODI::UTILS::REMEDY;
    const bool card = std::string(word) != "copy";
    CHECK(For(s.code, s.arg, s.todo, "", true).kind == (card ? Kind::UPSCALER : Kind::NONE), "with an upscaler on");
    CHECK(For(s.code, s.arg, s.todo, "", false).kind == Kind::NONE, "without one");
  }
  {
    SummaryInput in = Playing("slow");
    in.lostSustained = true;
    in.skipped = 40;
    const Summary s = Decide(in);
    CHECK(s.code == "frames_skipped" && s.more == 1, "back to 2D and frames still lost: both are said");
    CHECK(KODI::UTILS::REMEDY::For("second_view", "slow", "system", "", true).kind == KODI::UTILS::REMEDY::Kind::NONE,
          "an upscaler is not what the processor is short for");
  }
  {
    SummaryInput in = Playing("slow");
    in.video = false;
    CHECK(Decide(in).code == "ok", "nothing said without a video");
  }
  std::printf("%d checks, %d failed\n", checks, failed);
  return failed ? 1 : 0;
}
