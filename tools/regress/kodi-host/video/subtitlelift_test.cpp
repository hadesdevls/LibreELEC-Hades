// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// subtitlelift_test.cpp (3.0): subtitles above the controls of the player (SubtitleLift.h of the tree under test), on
// frames of 24 and 60 a second, at 1080 and 2160 lines. subtitlelift_src.py checks that the renderer and the skins use it.
//  - what the variable of a skin may say: a number, with the inset of a scope film taken off; anything else is nothing
//  - no controls: nothing moves, and no frame is asked for
//  - controls: the lines that they would cover go up together, by what they need and no more, the last one 12 of 1080
//    over them; every frame of the way is another picture, none after it; the same way back
//  - a sign, or a line far above the subtitle, stays; so does a page of text from the upper half
//  - other controls while they are up (a pause bar, information of the film): from where they are, without a jump
//  - in whole pixels, always; a new subtitle is where it belongs in its first frame
// -DOLD_RULE moves nothing, as Kodi, which must fail.
// Prints FAIL lines and "SUBTITLELIFT PASSED" or "SUBTITLELIFT FAILED (n)" last.
#include "cores/VideoPlayer/VideoRenderers/SubtitleLift.h"

#include <cstdio>

namespace
{
using namespace KODI::SUBTITLES::LIFT;
using Spans = std::vector<std::pair<float, float>>;
int failures = 0;

void check(bool ok, const std::string& what)
{
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

std::string S(float v)
{
  char b[32];
  std::snprintf(b, sizeof(b), "%.3f", static_cast<double>(v));
  return b;
}

struct Player
{
  Player(int fps, float lines) : frame(1000000 / fps), height(lines) {}

  Move Frame(std::optional<float> top, const Spans& drawn)
  {
    now += frame;
#ifndef OLD_RULE
    asked = lift.Follow(top, now);
#endif
    return lift.Of(drawn, 0.0f, height);
  }

  std::chrono::microseconds frame;
  float height;
  CLift lift;
  CLift::Clock::time_point now{};
  bool asked = false;
};

void Variable()
{
  check(!TopOf("", 0) && !TopOf("-", 0) && !TopOf("8a8", 0) && !TopOf(" 828", 0) && !TopOf("-828", 0) && !TopOf("99999", 0),
        "what is no number is nothing");
  check(TopOf("828", 0) == 828.0f / 1080.0f, "a number is a line of 1080");
  check(TopOf("828", 132) == 696.0f / 1080.0f, "the controls inside the picture of a scope film");
  check(TopOf("828", -50) == 828.0f / 1080.0f, "an inset is never down");
  check(!TopOf("360", 0) && TopOf("361", 0) && TopOf("1079", 0) && !TopOf("1080", 0) && !TopOf("0", 0), "from 361 to 1079");
}

void UpAndBack(int fps, float h)
{
  const std::string at = std::to_string(fps) + " fps, " + S(h) + ": ";
  const float u = h / 1080.0f;
  const Spans two{{900 * u, 950 * u}, {965 * u, 1015 * u}};
  Player p(fps, h);
  for (int i = 0; i < 5; ++i)
    check(p.Frame(std::nullopt, two) == Move{} && !p.asked && p.lift.Idle(), at + "no controls: nothing moves or is drawn again");
  const std::optional<float> top = TopOf("828", 0);
  float last = 0.0f;
  int frames = 0;
  for (; frames < 40; ++frames)
  {
    const Move m = p.Frame(top, two);
    if (!p.asked)
    {
      check(m.up == last, at + "the frame after the way is the last of it");
      break;
    }
    check(m.up >= last && m.up == std::round(m.up), at + "up, in whole pixels (" + S(last) + ", " + S(m.up) + ")");
    check(m.up == 0.0f || m.from == 900 * u, at + "both lines together");
    check(m.up - last < 0.6f * 199 * u, at + "no jump (" + S(last) + ", " + S(m.up) + ")");
    last = m.up;
  }
  check(last == std::round(1015 * u - 816 * u), at + "the last line 12 over the controls (up " + S(last) + ")");
  check(frames >= fps / 6 && frames <= fps / 4 + 1, at + "the way takes 200 ms (" + std::to_string(frames) + " frames)");
  check(p.Frame(top, two).up == last && !p.asked, at + "then nothing more is asked for");
  check(p.Frame(top, {{960 * u, 1010 * u}}) == (Move{960 * u, std::round(194 * u)}), at + "a new subtitle where it belongs at once");
  p.Frame(top, two);
  for (frames = 0; frames < 40; ++frames)
  {
    const Move m = p.Frame(std::nullopt, two);
    if (!p.asked)
      break;
    check(m.up <= last && m.up == std::round(m.up), at + "down again");
    last = m.up;
  }
  check(last == 0.0f && p.lift.Idle() && frames <= fps / 4 + 1, at + "at its own place again");
}

void WhatStays()
{
  Player p(60, 1080);
  const std::optional<float> top = TopOf("828", 0);
  for (int i = 0; i < 30; ++i)
    p.Frame(top, {});
  check(p.Frame(top, {{100, 160}, {960, 1010}}) == (Move{960, 194}), "a sign at the top stays");
  check(p.Frame(top, {{600, 680}, {960, 1010}}) == (Move{960, 194}), "a sign in the lower half, far over the subtitle, stays");
  check(p.Frame(top, {{845, 895}, {960, 1010}}) == (Move{845, 194}), "a line of the subtitle goes with it");
  check(p.Frame(top, {{700, 750}, {760, 810}}) == Move{}, "what is over the controls stays");
  check(p.Frame(top, {{700, 750}, {765, 822}}) == (Move{700, 6}), "only what it needs");
  check(p.Frame(top, {{300, 1010}}) == Move{}, "a page of text from the upper half stays");
  check(p.Frame(top, {{960, 1010}, {500, 570}, {600, 670}, {700, 770}, {800, 900}}) == Move{}, "and one in lines");
  check(p.Frame(top, {{940, 1010}, {830, 840}, {842, 900}}) == (Move{830, 194}), "in any order");
  check(p.Frame(top, {}) == Move{}, "no subtitle");
  check(p.lift.Of({{960, 1010}}, 0.0f, 0.0f) == Move{}, "no screen");
  // each half of a picture of two, one over the other
  check(p.lift.Of({{1020, 1045}}, 540.0f, 1080.0f) == (Move{1020, 97}), "the lower of two pictures");
}

void OtherControls()
{
  Player p(60, 1080);
  const Spans line{{980, 1050}};
  float last = 0.0f;
  const auto settle = [&](const char* said)
  {
    for (int i = 0; i < 30; ++i)
    {
      const float up = p.Frame(TopOf(said, 0), line).up;
      check(std::abs(up - last) < 60.0f, std::string("to ") + said + " without a jump (" + S(last) + ", " + S(up) + ")");
      last = up;
    }
    check(!p.asked, std::string(said) + " settled");
  };
  settle("1036");
  check(last == 26.0f, "over the bar of a pause (" + S(last) + ")");
  settle("828");
  check(last == 234.0f, "over the controls (" + S(last) + ")");
  settle("516");
  check(last == 546.0f, "over the information of the film (" + S(last) + ")");
  settle("828");
  check(last == 234.0f, "over the controls again (" + S(last) + ")");
  // turned round on its way
  for (int i = 0; i < 6; ++i)
    last = p.Frame(std::nullopt, line).up;
  check(last > 0.0f && last < 234.0f, "on its way down");
  settle("828");
}
} // namespace

int main()
{
  Variable();
  for (int fps : {24, 60})
    for (float h : {1080.0f, 2160.0f})
      UpAndBack(fps, h);
  WhatStays();
  OtherControls();
  std::printf(failures ? "SUBTITLELIFT FAILED (%d)\n" : "SUBTITLELIFT PASSED\n", failures);
  return failures ? 1 : 0;
}
