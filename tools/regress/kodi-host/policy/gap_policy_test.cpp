// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades, host test of what is shown for a Dolby Vision picture that is reconstructed
// and sent as HDR10 when it cannot be reconstructed (DVPlaybackPolicy.h: BaseLayerIsKnownPicture(),
// ConversionShowsBase(), ConversionRepeats(), as CLinuxRendererGLES::Render() and
// CWinSystemGbmGLESContext::RenderDVConversion() take them), and what follows where it is given up
// (ConversionGivenUpOf(), as CWinSystemGbmGLESContext::DisableDVConversion() takes it); since 1.3.1, what counts towards
// giving it up (ConversionGiveUpCount, as CLinuxRendererGLES::Render() takes it), the whole frame asked where a field
// is (ConversionDrawsWhole()), and what a stopped video says of its cause (ConversionStoppedTextOf()); their use in
// the source is gap_src.py's.
// Build: g++ -std=c++20 -Wall -Wextra -Werror -fsanitize=address,undefined
//        -I <tree>/xbmc/cores/VideoPlayer/DVDCodecs/Video gap_policy_test.cpp
#include "DVPlaybackPolicy.h"

#include <cstdio>
#include <string>

using namespace DVBRIDGE;

static int failures = 0;

static void Check(const char* what, bool ok)
{
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++failures;
}

// usable where a constant is
static_assert(BaseLayerIsKnownPicture(7, 6) && !BaseLayerIsKnownPicture(5, 0));
static_assert(ConversionShowsBase(true, true, true, false) && ConversionRepeats(true, true));

int main()
{
  // ---- which base layers are pictures by themselves, known by the record of the stream
  {
    bool ok = true;
    for (int c : {0, 1, 2, 4, 6})
      ok &= !BaseLayerIsKnownPicture(5, c);
    Check("profile 5: never (its base layer is in IPTPQc2), whatever its record says it is compatible with", ok);
    Check("AV1 profile 10 compatible with nothing: no; compatible with HDR10, SDR or HLG: yes",
          !BaseLayerIsKnownPicture(10, 0) && BaseLayerIsKnownPicture(10, 1) && BaseLayerIsKnownPicture(10, 2) &&
              BaseLayerIsKnownPicture(10, 4));
    Check("profiles 4, 7, 8 and 9: yes",
          BaseLayerIsKnownPicture(7, 6) && BaseLayerIsKnownPicture(8, 1) && BaseLayerIsKnownPicture(8, 2) &&
              BaseLayerIsKnownPicture(8, 4) && BaseLayerIsKnownPicture(4, 2) && BaseLayerIsKnownPicture(9, 2));
    ok = true;
    for (int c : {0, 1, 2, 4, 6})
      ok &= !BaseLayerIsKnownPicture(0, c) && !BaseLayerIsKnownPicture(-1, c);
    Check("a stream whose profile is not known: no (it may be profile 5)", ok);
  }
  // ---- whose base layer is shown where nothing reconstructed can be
  {
    int shown = 0;
    for (int picture = 0; picture < 2; ++picture)
      for (int pq = 0; pq < 2; ++pq)
        for (int bt2020 = 0; bt2020 < 2; ++bt2020)
          for (int mapped = 0; mapped < 2; ++mapped)
            shown += ConversionShowsBase(picture, pq, bt2020, mapped);
    Check("only a base layer that is a picture by itself, in PQ and BT.2020 (what the HDR10 output is set up for), "
          "where the reconstruction is not mapped to the display: 1 of the 16 cases",
          shown == 1 && ConversionShowsBase(true, true, true, false));
    Check("not a base layer of profile 5, of HLG or SDR (profile 8.4, 8.2), or under a mapping to the display",
          !ConversionShowsBase(BaseLayerIsKnownPicture(5, 6), true, true, false) &&
              !ConversionShowsBase(true, false, true, false) && !ConversionShowsBase(true, true, false, false) &&
              !ConversionShowsBase(true, true, true, true));
  }
  // ---- when the last picture reconstructed stands in for one that cannot be
  {
    Check("in the same run of the stream: always (a picture or a few without metadata: a still, as native output "
          "makes)",
          ConversionRepeats(true, true) && ConversionRepeats(true, false));
    Check("after a seek: not where the base layer can be shown instead (another place of the film), yes where it "
          "cannot (profile 5: better than nothing)",
          !ConversionRepeats(false, true) && ConversionRepeats(false, false));
  }
  // ---- what follows where the reconstruction is given up in a video (ConversionGivenUpOf(): 1.3.1, a profile 20
  // 3D film of a tester whose pictures could not be rebuilt then played its base view in false colours)
  {
    bool ok = true;
    for (int c : {0, 1, 2, 4, 6})
      ok &= ConversionGivenUpOf(5, c) == ConversionGivenUp::STOPPED;
    Check("profile 5: the video stops, whatever its record says its base layer is compatible with", ok);
    Check("profile 20 (MV-HEVC) and AV1 profile 10 compatible with nothing: the video stops",
          ConversionGivenUpOf(20, 0) == ConversionGivenUp::STOPPED &&
              ConversionGivenUpOf(10, 0) == ConversionGivenUp::STOPPED);
    ok = true;
    for (int c : {0, 1, 2, 4, 6})
      ok &= ConversionGivenUpOf(0, c) == ConversionGivenUp::STOPPED;
    Check("a stream whose profile is not known: the video stops (it may be profile 5)", ok);
    Check("profiles 7, 8.1, 8.2, 8.4, 20 with HLG and 10 with HDR10: played as Kodi plays it, from a picture",
          ConversionGivenUpOf(7, 6) == ConversionGivenUp::AS_KODI_PLAYS_IT &&
              ConversionGivenUpOf(8, 1) == ConversionGivenUp::AS_KODI_PLAYS_IT &&
              ConversionGivenUpOf(8, 2) == ConversionGivenUp::AS_KODI_PLAYS_IT &&
              ConversionGivenUpOf(8, 4) == ConversionGivenUp::AS_KODI_PLAYS_IT &&
              ConversionGivenUpOf(20, 4) == ConversionGivenUp::AS_KODI_PLAYS_IT &&
              ConversionGivenUpOf(10, 1) == ConversionGivenUp::AS_KODI_PLAYS_IT);
  }
  // ---- what counts towards giving the reconstruction up (ConversionGiveUpCount: 1.3.1, a frame with nothing to draw
  // into the window, a capture or a video window of no size, counted as a picture that could not be rebuilt, and two
  // seconds of them stopped a video whose base layer is no picture by itself)
  {
    ConversionGiveUpCount count;
    unsigned int at = 0;
    for (unsigned int s = 1; s <= 100 && at == 0; ++s)
      if (count.Drawn(-1, s))
        at = s;
    Check("48 pictures in a row not drawn: given up with the 48th", ConversionGiveUpCount::FAILURES == 48 && at == 48);
  }
  {
    ConversionGiveUpCount count;
    bool given = false;
    for (unsigned int s = 1; s <= 47; ++s)
      given |= count.Drawn(0, s);
    for (int i = 0; i < 200; ++i)
      given |= count.Drawn(-1, 47);
    Check("the last picture rebuilt shown in its place counts; the same picture drawn again (paused) counts once",
          !given && count.Failures() == 47 && count.Drawn(0, 48));
  }
  {
    ConversionGiveUpCount count;
    bool given = false;
    for (unsigned int s = 1; s <= 1000; ++s)
      given |= count.Drawn(CONVERSION_NOT_ASKED, s);
    Check("frames with nothing to draw into the window (a capture, a video window of no size): never given up",
          !given && count.Failures() == 0);
  }
  {
    ConversionGiveUpCount count;
    bool given = false;
    unsigned int s = 0;
    for (int i = 0; i < 47; ++i)
    {
      given |= count.Drawn(-1, ++s);
      given |= count.Drawn(CONVERSION_NOT_ASKED, ++s);
    }
    Check("... nor do they begin the count again: 47 pictures not drawn among them, and the next one gives it up",
          !given && count.Drawn(-1, ++s));
  }
  {
    ConversionGiveUpCount count;
    bool given = false;
    for (unsigned int s = 1; s <= 470; ++s)
      given |= count.Drawn(s % 47 == 0 ? 1 : -1, s);
    Check("a picture rebuilt begins the count again", !given);
  }
  // ---- a field asked of a picture (ConversionDrawsWhole(): 1.3.1, a field of a stream whose base layer is no
  // picture by itself was never drawn, and the video stopped two seconds later)
  {
    Check("a whole frame asked: rebuilt whole", ConversionDrawsWhole(false, true) && ConversionDrawsWhole(false, false));
    Check("a field of a stream whose base layer is no picture by itself (profile 5, 20 with compatibility 0): the "
          "frame rebuilt whole",
          ConversionDrawsWhole(true, BaseLayerIsKnownPicture(5, 0)) &&
              ConversionDrawsWhole(true, BaseLayerIsKnownPicture(20, 0)));
    Check("a field of one whose base layer is a picture (7, 8.1): as before, that base layer drawn by Kodi a field at "
          "a time",
          !ConversionDrawsWhole(true, BaseLayerIsKnownPicture(7, 6)) &&
              !ConversionDrawsWhole(true, BaseLayerIsKnownPicture(8, 1)));
  }
  // ---- what a stopped video says (1.3.1: the same notification for every cause)
  {
    const ConversionStoppedText pictures = ConversionStoppedTextOf(ConversionGiveUpCause::PICTURES);
    const ConversionStoppedText output = ConversionStoppedTextOf(ConversionGiveUpCause::OUTPUT);
    const ConversionStoppedText gpu = ConversionStoppedTextOf(ConversionGiveUpCause::GPU);
    Check("pictures not rebuilt: the notification it had (63841, Estuary 55841)",
          pictures.kodi == 63841 && pictures.estuary == 55841);
    Check("the output did not take the signal: its own (63842, 55842); the driver cannot run the bridge: its own "
          "(63843, 55843)",
          output.kodi == 63842 && output.estuary == 55842 && gpu.kodi == 63843 && gpu.estuary == 55843);
    const std::string a = ConversionGiveUpCauseText(ConversionGiveUpCause::PICTURES);
    const std::string b = ConversionGiveUpCauseText(ConversionGiveUpCause::OUTPUT);
    const std::string c = ConversionGiveUpCauseText(ConversionGiveUpCause::GPU);
    Check("the line of kodi.log names each cause apart",
          !a.empty() && !b.empty() && !c.empty() && a != b && b != c && a != c);
  }
  std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
  return failures != 0;
}
