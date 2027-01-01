// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Host test of what decides and places a Dolby Vision picture that is reconstructed and sent as HDR10: the
// rule and the geometry of DVPlaybackPolicy.h, and the text of DVPlaybackInfo.h
// (xbmc/cores/VideoPlayer/DVDCodecs/Video). Build: g++ -std=c++20 -Wall -Wextra -fsanitize=address,undefined
// -I <work repo>/xbmc/cores/VideoPlayer/DVDCodecs/Video dvconvert_test.cpp
#include "DVPlaybackInfo.h"
#include "DVPlaybackPolicy.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

using DVBRIDGE::ConversionEligible;
using DVBRIDGE::ConversionPlace;
using DVBRIDGE::PlaceConversion;
using Setting = DVBRIDGE::ConversionSetting;

static int failures = 0;

static void Check(const char* what, bool ok)
{
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what);
  if (!ok)
    ++failures;
}

static bool Near(float a, float b)
{
  return std::fabs(a - b) < 0.01f;
}

// the place of the whole of a picture, or of a part of it
static bool Is(const ConversionPlace& p, float sx0, float sy0, float sx1, float sy1, int x, int y, int w, int h)
{
  return p.valid && Near(p.srcX0, sx0) && Near(p.srcY0, sy0) && Near(p.srcX1, sx1) && Near(p.srcY1, sy1) &&
         p.dstX == x && p.dstY == y && p.dstWidth == w && p.dstHeight == h;
}

// the rule is usable where a constant is needed (profile, then what the record says its base layer is
// compatible with: 0 nothing, 1 HDR10, 2 SDR, 4 HLG, 6 Blu-ray)
static_assert(ConversionEligible(Setting::NEEDED, 5, 0, false, false, false, false));
static_assert(!ConversionEligible(Setting::NEEDED, 7, 6, true, false, false, false));

int main()
{
  // ---- (3.1) a record that says 6, the base layer of a disc, in a profile of one layer
  {
    using DVBRIDGE::CompatibilityOfOneLayer;
    bool ok = true;
    for (int profile : {8, 10})
      ok &= CompatibilityOfOneLayer(profile, 6, true) == 1 && CompatibilityOfOneLayer(profile, 6, false) == 6 &&
            DVBRIDGE::BaseLayerIsHdr10(profile, CompatibilityOfOneLayer(profile, 6, true)) &&
            !DVBRIDGE::BaseLayerIsHdr10(profile, 6);
    Check("8.6 and 10.6 are 8.1 and 10.1 where the stream is HDR10, and as they say where it is not", ok);
    ok = true;
    for (int profile : {0, 4, 5, 7, 8, 9, 10, 20})
      for (int compatible : {0, 1, 2, 4, 6})
        for (bool hdr10 : {false, true})
          ok &= (compatible == 6 && hdr10 && (profile == 8 || profile == 10)) ||
                CompatibilityOfOneLayer(profile, compatible, hdr10) == compatible;
    Check("every other record is as it says: that of a disc too (7.6)", ok);
  }
  // ---- which streams
  {
    bool ok = true;
    for (bool layer : {false, true})
      for (int compatible : {0, 1, 2, 4, 6})
        ok &= ConversionEligible(Setting::NEEDED, 5, compatible, layer, false, false, false) &&
              ConversionEligible(Setting::ALSO_ENHANCEMENT, 5, compatible, layer, false, false, false);
    Check("profile 5, whose base layer is no picture by itself, is reconstructed with either setting", ok);
    Check("... and so is profile 10 (AV1) when its base layer is compatible with nothing",
          ConversionEligible(Setting::NEEDED, 10, 0, false, false, false, false) &&
              ConversionEligible(Setting::ALSO_ENHANCEMENT, 10, 0, false, false, false, false));
    ok = true;
    for (int profile : {0, 4, 7, 8, 9, 10, 20})
      for (int compatible : {0, 1, 2, 4, 6})
        for (bool layer : {false, true})
          ok &= !ConversionEligible(Setting::NEEDED, profile, compatible, layer, false, false, false) ||
                ((profile == 10 || profile == 20) && compatible == 0);
    Check("no other stream is, unless it is asked for: their base layer is played as before", ok);
    Check("asked for, profile 7 with its enhancement layer is; without one, and any other profile, is not",
          ConversionEligible(Setting::ALSO_ENHANCEMENT, 7, 6, true, false, false, false) &&
              !ConversionEligible(Setting::ALSO_ENHANCEMENT, 7, 6, false, false, false, false) &&
              !ConversionEligible(Setting::ALSO_ENHANCEMENT, 8, 1, true, false, false, false) &&
              !ConversionEligible(Setting::ALSO_ENHANCEMENT, 10, 1, true, false, false, false) &&
              !ConversionEligible(Setting::ALSO_ENHANCEMENT, 4, 2, true, false, false, false) &&
              !ConversionEligible(Setting::ALSO_ENHANCEMENT, 0, 0, true, false, false, false));
    ok = true;
    for (int profile : {5, 7, 10})
    {
      ok &= !ConversionEligible(Setting::NEVER, profile, 0, true, false, false, false);
      ok &= !ConversionEligible(Setting::ALSO_ENHANCEMENT, profile, 0, true, true, false, false);
      ok &= !ConversionEligible(Setting::ALSO_ENHANCEMENT, profile, 0, true, false, true, false);
      ok &= !ConversionEligible(Setting::ALSO_ENHANCEMENT, profile, 0, true, false, false, true);
    }
    Check("never when it is turned off, with a software decoder, or with interlaced or stereoscopic video", ok);
    // the same rule says for which streams a picture that comes with the RPU of an earlier one is drawn
    // with it (the decoder asks it)
    ok = true;
    for (int profile : {0, 4, 5, 7, 8, 9, 10, 20})
      for (int compatible : {0, 1, 2, 4, 6})
        ok &= DVBRIDGE::BaseLayerIsNoPicture(profile, compatible) ==
              (profile == 5 || ((profile == 10 || profile == 20) && compatible == 0));
    Check("the base layer is no picture by itself in profile 5, and in profiles 10 and 20 when it is compatible "
          "with nothing (20.0 is IPT-PQ-c2 as Dolby's table of profiles defines it; it was shown as PQ before: "
          "green and purple); in every other stream it is one", ok);
    // Hades: profile 20, Dolby Vision in MV-HEVC: rebuilt and sent as HDR10 where its base layer is no
    // picture (with either setting), and natively only where it was tried; its base view decoded by the processor goes to the bridge as
    // profile 5 does; the subtitles of a 20.0 video are those of a PQ video
    Check("profile 20.0 is reconstructed with either setting, as profile 5",
          ConversionEligible(Setting::NEEDED, 20, 0, false, false, false, false) &&
              ConversionEligible(Setting::NO_PICTURE_ONLY, 20, 0, false, false, false, false) &&
              !ConversionEligible(Setting::NEEDED, 20, 4, false, false, false, false));
    ok = true;
    for (int profile : {0, 4, 5, 7, 8, 9, 10})
      ok &= DVBRIDGE::NativeProfile(profile, false) && DVBRIDGE::NativeProfile(profile, true);
    Check("profile 20 does not go out natively where nobody tried it; every other profile may",
          ok && !DVBRIDGE::NativeProfile(20, false));
    Check("(3.0) tried with this display (videoscreen.hadesdvprofile20), profile 20 goes out natively, whatever its base layer",
          DVBRIDGE::NativeProfile(20, true));
    // (3.0) what follows from a stream's profile, for one of profile 20 as for the one of a single view that its base
    // layer is that of: 20.0 as 5 (IPT-PQ-c2), 20.4 as 8.4 (HLG). Every question of this file that takes the profile
    ok = true;
    int asked = 0;
    for (const auto& same : {std::pair{std::pair{20, 0}, std::pair{5, 0}}, std::pair{std::pair{20, 4}, std::pair{8, 4}}})
    {
      const auto [p20, c20] = same.first;
      const auto [p2d, c2d] = same.second;
      const auto alike = [&](auto a, auto b) { ok &= a == b; ++asked; };
      alike(DVBRIDGE::BaseLayerIsNoPicture(p20, c20), DVBRIDGE::BaseLayerIsNoPicture(p2d, c2d));
      alike(DVBRIDGE::BaseLayerIsKnownPicture(p20, c20), DVBRIDGE::BaseLayerIsKnownPicture(p2d, c2d));
      alike(DVBRIDGE::BaseLayerIsHdr10(p20, c20), DVBRIDGE::BaseLayerIsHdr10(p2d, c2d));
      alike(DVBRIDGE::BaseLayerTransferOf(p20, c20), DVBRIDGE::BaseLayerTransferOf(p2d, c2d));
      alike(DVBRIDGE::ConversionGivenUpOf(p20, c20), DVBRIDGE::ConversionGivenUpOf(p2d, c2d));
      alike(DVBRIDGE::CpuPicturesEligible(p20, false, true), DVBRIDGE::CpuPicturesEligible(p2d, false, true));
      for (const bool pq : {false, true})
        alike(DVBRIDGE::BaseLayerComposable(DVBRIDGE::BaseLayerTransferOf(p20, c20), pq),
              DVBRIDGE::BaseLayerComposable(DVBRIDGE::BaseLayerTransferOf(p2d, c2d), pq));
      for (int choice = 0; choice <= 8; ++choice)
      {
        const auto c = static_cast<DVBRIDGE::OutputChoice>(choice);
        alike(DVBRIDGE::OutputChoiceOffered(c, p20, c20), DVBRIDGE::OutputChoiceOffered(c, p2d, c2d));
        for (const Setting s : {Setting::NEVER, Setting::NO_PICTURE_ONLY, Setting::NEEDED, Setting::ALSO_ENHANCEMENT,
                                Setting::EVERY})
          for (int bits = 0; bits < 8; ++bits)
            alike(DVBRIDGE::ConversionTargetOf(bits & 1, bits & 2, s, bits & 4, c, p20, c20, false, false, false, false),
                  DVBRIDGE::ConversionTargetOf(bits & 1, bits & 2, s, bits & 4, c, p2d, c2d, false, false, false, false));
      }
    }
    Check("(3.0) and every rule that asks the profile answers for 20.0 what it answers for 5, and for 20.4 what for 8.4 "
          "(754 questions): an HLG base layer is composed where its RPU says that its picture is in ST 2084, and plays as "
          "HLG otherwise",
          ok && asked == 754 && !DVBRIDGE::BaseLayerComposable(DVBRIDGE::BaseLayerTransferOf(20, 4), false) &&
              DVBRIDGE::BaseLayerComposable(DVBRIDGE::BaseLayerTransferOf(20, 4), true));
    // (3.0) at 47.952 and 48 Hz no mode carries native Dolby Vision, whatever the display: a film of that rate keeps the
    // mode that it has without it (dvraster_test.cpp, mode48/mode48_choice.cpp), and there 20.0 is rebuilt as HDR10
    ok = true;
    for (const double hz : {48000.0 / 1001, 48.0, 100.0, 120000.0 / 1001, 120.0})
      for (const auto rasters : {DVBRIDGE::Rasters::ONLY_2160, DVBRIDGE::Rasters::BOTH, DVBRIDGE::Rasters::ONLY_1080})
        ok &= !DVBRIDGE::IsTransportMode(3840, 2160, hz, false, rasters) &&
              !DVBRIDGE::IsTransportMode(1920, 1080, hz, false, rasters);
    Check("(3.0) at 47.952 and 48 Hz, and above 60, no mode carries native Dolby Vision; profile 20.0 is rebuilt as HDR10 "
          "there, as profile 5 is", ok && DVBRIDGE::ConversionTargetOf(true, false, Setting::NEEDED, false,
                                                                      DVBRIDGE::OutputChoice::AUTOMATIC, 20, 0, false,
                                                                      false, false, false) == DVBRIDGE::ConversionTarget::HDR10);
    // (3.0) a base layer that is no picture by itself is never shown, but for a video that says itself that it is HDR10
    // and had no RPU at all (coded again, with the record of its source), and never of profile 20
    ok = true;
    for (int profile : {0, 4, 5, 7, 8, 9, 10, 20})
      for (int compatible : {0, 1, 2, 4, 6})
        for (int bits = 0; bits < 4; ++bits)
        {
          const bool read = bits & 1, hdr10 = bits & 2;
          const bool never = profile == 5 ? read || !hdr10
                             : compatible ? false
                             : profile == 10 ? read || !hdr10 : profile == 20;
          ok &= DVBRIDGE::BaseLayerNeverShown(profile, compatible, read, hdr10) == never;
        }
    Check("(3.0) the base layer of 5, 10.0 and 20.0 is never shown, with or without its RPU; but of 5 or 10 without any RPU "
          "whose pictures say that they are HDR10; any other base layer is a picture", ok);
    Check("the pictures of profile 20 that the processor decodes go to the bridge, with their own RPU only",
          DVBRIDGE::CpuPicturesEligible(20, false, true) && !DVBRIDGE::CpuPicturesEligible(20, false, false) &&
              !DVBRIDGE::CpuPicturesEligible(7, true, true) && DVBRIDGE::CpuPicturesEligible(5, false, true));
    Check("only a picture of an HEVC stream can come with the metadata of an earlier one, when it has no RPU as "
          "coded; the metadata of an AV1 picture is its own (seventh review: every AV1 picture counted as one "
          "without its metadata)",
          DVBRIDGE::RpuRepeated(true, false) && !DVBRIDGE::RpuRepeated(true, true) &&
              !DVBRIDGE::RpuRepeated(false, false) && !DVBRIDGE::RpuRepeated(false, true));
    // (2.0: an RPU of another type than 2, which FFmpeg's parser passes over with success and the metadata of the
    // RPU it read before, counted as the picture's own: a stream of them kept the metadata of one scene for ever)
    const uint8_t type2[] = {25, 0x08, 0x09, 0x00};        // prefix 25, rpu_type 2, rpu_format 0x009 (the start of
                                                           // the RPUs of a real stream)
    const uint8_t type2High[] = {25, 0x0b, 0xff};          // type 2 with the top bits of rpu_format set
    const uint8_t type3[] = {25, 0x0c, 0x09, 0x00};        // type 3
    const uint8_t type0[] = {25, 0x00, 0x09, 0x00};        // type 0
    const uint8_t type63[] = {25, 0xfc, 0x09, 0x00};       // type 63
    const uint8_t noPrefix[] = {0x19 + 1, 0x08, 0x09};     // another prefix
    Check("an RPU as coded that FFmpeg read is of type 2, after the prefix 25 of an RPU in a NAL unit; one of another "
          "type, or too short to tell, is one it did not read: its picture counts as one without its own RPU",
          DVBRIDGE::CodedRpuRead(type2, sizeof type2) && DVBRIDGE::CodedRpuRead(type2High, sizeof type2High) &&
              !DVBRIDGE::CodedRpuRead(type3, sizeof type3) && !DVBRIDGE::CodedRpuRead(type0, sizeof type0) &&
              !DVBRIDGE::CodedRpuRead(type63, sizeof type63) && !DVBRIDGE::CodedRpuRead(noPrefix, sizeof noPrefix) &&
              !DVBRIDGE::CodedRpuRead(type2, 1) && !DVBRIDGE::CodedRpuRead(nullptr, 4) &&
              DVBRIDGE::RpuRepeated(true, DVBRIDGE::CodedRpuRead(type3, sizeof type3)) &&
              !DVBRIDGE::RpuRepeated(true, DVBRIDGE::CodedRpuRead(type2, sizeof type2)));
    // (2.0: after a seek, the first return of a stream that had left its RPUs waits no longer than its first return
    // did, DV_RPU_BACK; the doubled count goes on should it leave again; a seek on its own RPUs changes nothing)
    Check("the pictures in a row with their RPU to return: after a seek that found the stream without them, at most "
          "those of a first return; otherwise its count",
          DVBRIDGE::RpuBackNeeded(96, 48, true) == 48 && DVBRIDGE::RpuBackNeeded(1440, 48, true) == 48 &&
              DVBRIDGE::RpuBackNeeded(48, 48, true) == 48 && DVBRIDGE::RpuBackNeeded(96, 48, false) == 96 &&
              DVBRIDGE::RpuBackNeeded(1440, 48, false) == 1440);
  }

  // ---- where the picture goes: the rectangles are Kodi's (source part, place in the window; top left origin)
  {
    Check("a picture that fills the window",
          Is(PlaceConversion(0, 0, 3840, 2160, 0, 0, 3840, 2160, 3840, 2160, 3840, 2160), 0, 0, 3840, 2160, 0, 0,
             3840, 2160));
    Check("a 1920x1080 picture scaled to a 3840x2160 window",
          Is(PlaceConversion(0, 0, 1920, 1080, 0, 0, 3840, 2160, 1920, 1080, 3840, 2160), 0, 0, 1920, 1080, 0, 0,
             3840, 2160));
    Check("a 3840x1608 picture between two bars",
          Is(PlaceConversion(0, 0, 3840, 1608, 0, 276, 3840, 1884, 3840, 1608, 3840, 2160), 0, 0, 3840, 1608, 0,
             276, 3840, 1608));
    Check("a 1440x1080 picture between two pillars",
          Is(PlaceConversion(0, 0, 1440, 1080, 480, 0, 3360, 2160, 1440, 1080, 3840, 2160), 0, 0, 1440, 1080, 480,
             0, 2880, 2160));
    Check("a 3840x2160 picture in a 1920x1080 window (the GUI is limited to it)",
          Is(PlaceConversion(0, 0, 3840, 2160, 0, 0, 1920, 1080, 3840, 2160, 1920, 1080), 0, 0, 3840, 2160, 0, 0,
             1920, 1080));
    // Zoomed to 133 %: Kodi places the picture past the window on every side, 5107.2x2872.8 around its centre.
    const ConversionPlace zoom =
        PlaceConversion(0, 0, 3840, 2160, -633.6f, -356.4f, 4473.6f, 2516.4f, 3840, 2160, 3840, 2160);
    Check("zoomed past the window: the window is filled with the middle of the picture, in the same proportion",
          Is(zoom, 476.39f, 267.97f, 3363.61f, 1892.03f, 0, 0, 3840, 2160) &&
              Near((zoom.srcX1 - zoom.srcX0) / 3840.0f, 3840.0f / 5107.2f) &&
              Near((zoom.srcY1 - zoom.srcY0) / 2160.0f, 2160.0f / 2872.8f));
    Check("shifted down and to the right: what leaves the window is cut off the picture too",
          Is(PlaceConversion(0, 0, 3840, 2160, 100.4f, 50.6f, 3940.4f, 2210.6f, 3840, 2160, 3840, 2160), 0, 0,
             3739.6f, 2109.4f, 100, 51, 3740, 2109));
    Check("shifted up and to the left",
          Is(PlaceConversion(0, 0, 3840, 2160, -100, -50, 3740, 2110, 3840, 2160, 3840, 2160), 100, 50, 3840, 2160,
             0, 0, 3740, 2110));
    Check("a part of the picture that Kodi cut out (a view mode that crops) is the part that is drawn",
          Is(PlaceConversion(0, 276, 3840, 1884, 0, 0, 3840, 2160, 3840, 2160, 3840, 2160), 0, 276, 3840, 1884, 0,
             0, 3840, 2160));
    Check("edges between pixels go to the nearest one",
          Is(PlaceConversion(0, 0, 100, 100, 0.4f, 0.5f, 100.6f, 99.5f, 100, 100, 200, 200), 0, 0, 100, 100, 0, 1,
             101, 99));
    Check("a source part that reaches past the picture is cut to it",
          Is(PlaceConversion(-5, -5, 3845, 2165, 0, 0, 3840, 2160, 3840, 2160, 3840, 2160), 0, 0, 3840, 2160, 0, 0,
             3840, 2160));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    bool none = true;
    none &= !PlaceConversion(0, 0, 3840, 2160, 10, 10, 10.5f, 500, 3840, 2160, 3840, 2160).valid; // no width
    none &= !PlaceConversion(0, 0, 0.5f, 2160, 0, 0, 3840, 2160, 3840, 2160, 3840, 2160).valid;
    none &= !PlaceConversion(0, 0, 3840, 2160, 4000, 0, 5000, 2160, 3840, 2160, 3840, 2160).valid; // outside
    none &= !PlaceConversion(0, 0, 3840, 2160, -5000, 0, -4000, 2160, 3840, 2160, 3840, 2160).valid;
    none &= !PlaceConversion(0, 0, 3840, 2160, 0, 2161, 3840, 4000, 3840, 2160, 3840, 2160).valid;
    none &= !PlaceConversion(0, 0, 3840, 2160, 0, 0, 3840, 2160, 0, 2160, 3840, 2160).valid; // no picture
    none &= !PlaceConversion(0, 0, 3840, 2160, 0, 0, 3840, 2160, 3840, 2160, 3840, 0).valid; // no window
    none &= !PlaceConversion(3840, 2160, 0, 0, 0, 0, 3840, 2160, 3840, 2160, 3840, 2160).valid; // inverted
    none &= !PlaceConversion(0, 0, 3840, 2160, 3840, 2160, 0, 0, 3840, 2160, 3840, 2160).valid;
    for (float bad : {nan, inf, -inf})
    {
      none &= !PlaceConversion(bad, 0, 3840, 2160, 0, 0, 3840, 2160, 3840, 2160, 3840, 2160).valid;
      none &= !PlaceConversion(0, 0, bad, 2160, 0, 0, 3840, 2160, 3840, 2160, 3840, 2160).valid;
      none &= !PlaceConversion(0, 0, 3840, 2160, bad, 0, 3840, 2160, 3840, 2160, 3840, 2160).valid;
      none &= !PlaceConversion(0, 0, 3840, 2160, 0, 0, 3840, bad, 3840, 2160, 3840, 2160).valid;
    }
    Check("nothing to draw: no width, outside the window, no picture, no window, inverted, or not numbers", none);

    // whatever the rectangles, a place that is valid lies in the window and in the picture
    unsigned int seed = 7;
    const auto next = [&seed](float low, float high) {
      seed = seed * 1103515245u + 12345u;
      return low + (high - low) * static_cast<float>((seed >> 8) & 0xffff) / 65535.0f;
    };
    bool inside = true;
    unsigned int valid = 0;
    for (int i = 0; i < 200000; ++i)
    {
      const int pw = 16 + static_cast<int>(next(0, 4000)), ph = 16 + static_cast<int>(next(0, 2200));
      const int ww = 16 + static_cast<int>(next(0, 4000)), wh = 16 + static_cast<int>(next(0, 2200));
      const float sx = next(-50, static_cast<float>(pw)), sy = next(-50, static_cast<float>(ph));
      const float dx = next(-3000, 3000), dy = next(-2000, 2000);
      const ConversionPlace p = PlaceConversion(sx, sy, sx + next(0, 5000), sy + next(0, 3000), dx, dy,
                                                dx + next(0, 9000), dy + next(0, 6000), pw, ph, ww, wh);
      if (!p.valid)
        continue;
      ++valid;
      inside &= p.dstX >= 0 && p.dstY >= 0 && p.dstWidth >= 1 && p.dstHeight >= 1 && p.dstX <= ww - p.dstWidth &&
                p.dstY <= wh - p.dstHeight && p.srcX0 >= 0 && p.srcY0 >= 0 && p.srcX1 <= static_cast<float>(pw) &&
                p.srcY1 <= static_cast<float>(ph) && p.srcX1 - p.srcX0 >= 1 && p.srcY1 - p.srcY0 >= 1;
    }
    std::printf("      200000 random pairs of rectangles: %u give a place\n", valid);
    Check("every place that is given lies in the window, and its part in the picture", inside && valid > 20000);
  }

  // ---- what the player information says of the output
  {
    using I = CDVPlaybackInfo;
    Check("native output is named as before",
          I::Detail("dvhe.07.06", I::HDMI | I::FEL | I::CM4) == "dvhe.07.06 FEL, CM4, HDMI DV" &&
              I::Detail("dvhe.08.06", I::HDMI) == "dvhe.08.06, CM2.9, HDMI DV" && I::Detail("x", 0) == "x");
    Check("sent as HDR10: said so, with FEL when the residual was drawn, and once",
          I::Detail("dvhe.05.06", I::HDR10) == "dvhe.05.06, HDR10" &&
              I::Detail("dvhe.07.06", I::HDR10 | I::FEL) == "dvhe.07.06 FEL, HDR10" &&
              I::Detail("dvhe.07.06 FEL", I::HDR10 | I::FEL) == "dvhe.07.06 FEL, HDR10");
    // what the player gives of a profile 7 stream, as the library keeps it
    Check("the profile and its layer are two words",
          I::Detail("7FEL", I::HDMI | I::FEL | I::CM4) == "7 FEL, CM4, HDMI DV" &&
              I::Detail("7MEL", I::HDR10) == "7 MEL, HDR10" && I::Detail("7FEL", I::SDR | I::FEL) == "7 FEL, SDR" &&
              I::Detail("7", I::HDMI | I::FEL) == "7 FEL, CM2.9, HDMI DV" && I::Detail("8.1", I::HDMI) == "8.1, CM2.9, HDMI DV");
    Check("the detail is as it is kept while nothing has gone out", I::Detail("7FEL", 0) == "7FEL");
  }
  std::printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
  return failures != 0;
}
