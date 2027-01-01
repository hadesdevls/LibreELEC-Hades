// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY: a 3D video and the Dolby Vision bridge (xbmc/utils/Stereo3DVideo.h of the tree): how a
// 3D video goes out (videoscreen.hades3dcolour), which 3D pictures the bridge draws (where the eyes are split, every
// picture, as the same picture in 2D, so that the rules of 2D decide how it is mapped), the views of a packed picture cut at the seam and placed in the eye Kodi draws, the timing
// of the views of a frame, the gamut of SDR in 3D (SdrWide.h: only a 3D mode that puts both eyes into one picture
// keeps BT.709), Dolby Vision profile 20 in 3D (MultiviewChoice.h: KeptToOneView()), a picture of a 2D video where
// the window is split between the eyes (the GUI side by side or top and bottom, as for AR glasses: PlainEyePlace(),
// placed in the eye and moved to the eye Kodi draws), native output (Dolby Vision, HDR over the tunnel) never where the
// window is split between the eyes (NativeOutputTakes()), and the callers in the tree.
// -DOLD_RULE: the rules before (no 3D picture drawn by the bridge, profile 20 always one view, every 3D mode BT.709,
// a 2D picture placed as Kodi gives it in every eye, native output in every 3D mode of the window), which must fail.
//
// Prints "ok:"/"FAIL:" lines and "<n> failed".
#include "cores/VideoPlayer/MultiviewChoice.h"
#include "utils/SdrWide.h"
#include "utils/Stereo3DVideo.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

namespace S = KODI::UTILS::STEREO3D;
namespace W = KODI::UTILS::SDRWIDE;
using M = RenderStereoMode;
using V = RenderStereoView;

static int g_failures = 0;
static void Check(bool ok, const std::string& what)
{
  std::printf("%s %s\n", ok ? "ok:  " : "FAIL:", what.c_str());
  if (!ok)
    ++g_failures;
}

static bool Near(float a, float b)
{
  return std::fabs(a - b) < 1e-3f;
}

#ifdef OLD_RULE
// the rules before: no 3D picture drawn by the bridge, profile 20 kept to one view, every 3D mode in BT.709
static bool Takes(bool, S::Choice, int, M)
{
  return false;
}
static bool Kept(int profile, int compatibility, bool)
{
  return profile == 20 && compatibility == 0;
}
static bool StereoRefused(M mode)
{
  return mode != M::OFF;
}
static bool Plain(M, V, S::Rect&, S::Rect&, float, float, float, float, float& shiftX, float& shiftY)
{
  shiftX = shiftY = 0.0f;
  return true;
}
static bool NativeTakes(M)
{
  return true;
}
#else
static bool Takes(bool noPicture, S::Choice, int, M mode)
{
  // (the choice for 3D and the gamut of SDR decide what the picture goes out as, not who draws it)
  return S::BridgeTakes(noPicture, mode);
}
static bool Kept(int profile, int compatibility, bool rebuilt)
{
  return KODI::MULTIVIEW::KeptToOneView(profile, compatibility, rebuilt);
}
static bool StereoRefused(M mode)
{
  return S::MixesEyes(mode);
}
static bool Plain(M mode,
                  V view,
                  S::Rect& source,
                  S::Rect& dest,
                  float eyeWidth,
                  float eyeHeight,
                  float originX,
                  float originY,
                  float& shiftX,
                  float& shiftY)
{
  return S::PlainEyePlace(mode, view, source, dest, eyeWidth, eyeHeight, originX, originY, shiftX, shiftY);
}
static bool NativeTakes(M mode)
{
  return S::NativeOutputTakes(mode);
}
#endif

static std::string Read(const std::string& path)
{
  std::ifstream f(std::string(KODI_TREE) + "/" + path);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

static const M MODES[] = {M::OFF,
                          M::SPLIT_HORIZONTAL,
                          M::SPLIT_VERTICAL,
                          M::ANAGLYPH_RED_CYAN,
                          M::ANAGLYPH_GREEN_MAGENTA,
                          M::ANAGLYPH_YELLOW_BLUE,
                          M::INTERLACED,
                          M::CHECKERBOARD,
                          M::HARDWAREBASED,
                          M::MONO};

int main()
{
  // --- the setting
  Check(S::ChoiceOfSetting(0) == S::Choice::AUTOMATIC && S::ChoiceOfSetting(1) == S::Choice::HDR &&
            S::ChoiceOfSetting(2) == S::Choice::SDR_BT2020 && S::ChoiceOfSetting(3) == S::Choice::SDR_BT709 &&
            S::ChoiceOfSetting(7) == S::Choice::AUTOMATIC && S::ChoiceOfSetting(-1) == S::Choice::AUTOMATIC,
        "the values of videoscreen.hades3dcolour (anything else: Automatic)");
  // (1.2.2: Automatic for each display: SDR until Check picture and sound found HDR in 3D there, Stereo3DVideo.h)
  const S::HdrIn3D unknown = S::HdrIn3D::NOT_CHECKED;
  Check(S::AsSdr(S::Choice::AUTOMATIC, unknown) && !S::AsSdr(S::Choice::HDR, unknown) &&
            S::AsSdr(S::Choice::SDR_BT2020, unknown) && S::AsSdr(S::Choice::SDR_BT709, unknown) &&
            S::ChoosesSdr(S::Choice::AUTOMATIC, unknown) && !S::ChoosesSdr(S::Choice::HDR, unknown),
        "SDR or HDR, nothing checked on the display: Automatic SDR; HDR only where chosen; the SDR choices SDR");
  bool containers = true;
  for (int g = 0; g < 3; ++g)
    containers = containers && S::Container(S::Choice::AUTOMATIC, g) == 1 &&
                 S::Container(S::Choice::HDR, g) == g && S::Container(S::Choice::SDR_BT2020, g) == 1 &&
                 S::Container(S::Choice::SDR_BT709, g) == 0;
  Check(containers, "the gamut of SDR: BT.2020 asked for at Automatic, the setting's for HDR, BT.2020 and BT.709 as "
                    "chosen");

  // --- which 3D pictures the bridge draws
  bool defaultSplit = true, noPictureAll = true, sdrSplit = true, mixedNone = true;
  for (const M mode : MODES)
  {
    noPictureAll = noPictureAll && Takes(true, S::Choice::AUTOMATIC, 0, mode);
    // (1.3: interlaced is drawn top and bottom, an eye in each half, and its lines interleaved as the frame goes
    // out: two pictures, which the bridge draws as it draws over/under)
    const bool mixes = mode == M::ANAGLYPH_RED_CYAN || mode == M::ANAGLYPH_GREEN_MAGENTA ||
                       mode == M::ANAGLYPH_YELLOW_BLUE || mode == M::CHECKERBOARD || mode == M::HARDWAREBASED;
    for (const S::Choice c : {S::Choice::SDR_BT2020, S::Choice::SDR_BT709})
      if (mixes)
        mixedNone = mixedNone && !Takes(false, c, S::Container(c, 0), mode);
      else
        sdrSplit = sdrSplit && Takes(false, c, S::Container(c, 0), mode);
    if (mixes)
      mixedNone = mixedNone && !Takes(false, S::Choice::AUTOMATIC, 1, mode) &&
                  !Takes(false, S::Choice::AUTOMATIC, 0, mode) && !Takes(false, S::Choice::HDR, 0, mode);
    else
    {
      sdrSplit = sdrSplit && Takes(false, S::Choice::AUTOMATIC, 1, mode) && Takes(false, S::Choice::AUTOMATIC, 2, mode);
      defaultSplit = defaultSplit && Takes(false, S::Choice::AUTOMATIC, 0, mode) && Takes(false, S::Choice::HDR, 0, mode);
    }
  }
  Check(defaultSplit, "the default (Automatic, BT.709) and HDR: a 3D picture is drawn by the bridge where the eyes are "
                      "split, as the same picture in 2D, so that the rules of 2D decide how it goes out (HDR passed "
                      "through; SDR by the method of the video, the reference method of the bridge by default): 3D is "
                      "mapped as 2D is");
  Check(noPictureAll, "a 3D picture whose base layer is no picture by itself (profile 20) is drawn by the bridge in "
                      "every way of showing 3D");
  Check(sdrSplit, "SDR chosen for 3D, or a gamut wider than BT.709: drawn by the bridge where the eyes are split, in 2D "
                  "of a 3D video and without a 3D mode");
  Check(mixedNone, "... and not where the eyes are put into one picture (anaglyph, interlaced, checkerboard): Kodi's own "
                   "way, which draws through the masks");

  // --- the packing and the views
  Check(S::PackingOf("left_right") == S::Packing::SIDE_BY_SIDE && S::PackingOf("right_left") == S::Packing::SIDE_BY_SIDE &&
            S::PackingOf("top_bottom") == S::Packing::TOP_AND_BOTTOM &&
            S::PackingOf("bottom_top") == S::Packing::TOP_AND_BOTTOM && S::PackingOf("") == S::Packing::NONE &&
            S::PackingOf("mono") == S::Packing::NONE && S::PackingOf("block_lr") == S::Packing::NONE &&
            S::PackingOf("row_interleaved_lr") == S::Packing::NONE &&
            S::PackingOf(KODI::MULTIVIEW::PACKED_STEREO_MODE) == S::Packing::SIDE_BY_SIDE,
        "the packing of a stereo mode as Kodi's renderer cuts it (GetFlagsStereoMode()); MVC and MV-HEVC side by side");
  Check(S::ViewsFit(S::Packing::SIDE_BY_SIDE, 7680, 2160, 4096, 2304) &&
            S::ViewsFit(S::Packing::TOP_AND_BOTTOM, 3840, 4320, 4096, 2304) &&
            S::ViewsFit(S::Packing::SIDE_BY_SIDE, 3840, 1080, 4096, 2304) &&
            !S::ViewsFit(S::Packing::SIDE_BY_SIDE, 8200, 2160, 4096, 2304) &&
            !S::ViewsFit(S::Packing::SIDE_BY_SIDE, 3842, 2160, 4096, 2304) &&
            !S::ViewsFit(S::Packing::TOP_AND_BOTTOM, 1920, 2162, 4096, 2304) &&
            !S::ViewsFit(S::Packing::NONE, 1920, 1080, 4096, 2304),
        "the views fit: two 3840x2160 views side by side or one above the other; not views of odd sizes nor larger");

  S::Part p[2];
  // left eye of a picture of two 3840x2160 views, into an eye of 1920x2160 (side by side (half) of 2160p)
  int n = S::Parts(S::Packing::SIDE_BY_SIDE, 7680, 2160, {0, 0, 3840, 2160}, {0, 0, 1920, 2160}, p);
  Check(n == 1 && p[0].view == 0 && p[0].x == 0 && p[0].size.width == 3840 && p[0].size.height == 2160 &&
            Near(p[0].source.x2, 3840) && Near(p[0].dest.x2, 1920),
        "the left eye: the left view whole, into the eye");
  n = S::Parts(S::Packing::SIDE_BY_SIDE, 7680, 2160, {3840, 0, 7680, 2160}, {0, 0, 1920, 2160}, p);
  Check(n == 1 && p[0].view == 1 && p[0].x == 3840 && Near(p[0].source.x1, 0) && Near(p[0].source.x2, 3840) &&
            Near(p[0].dest.x1, 0) && Near(p[0].dest.x2, 1920),
        "the right eye: the right view, in its own pixels");
  n = S::Parts(S::Packing::SIDE_BY_SIDE, 7680, 2160, {0, 0, 7680, 2160}, {0, 270, 3840, 1350}, p);
  Check(n == 2 && p[0].view == 0 && p[1].view == 1 && Near(p[0].dest.x2, 1920) && Near(p[1].dest.x1, 1920) &&
            Near(p[1].dest.x2, 3840) && Near(p[0].dest.y1, 270) && Near(p[1].dest.y2, 1350),
        "the whole picture (no 3D way of showing it): both views, each into its half of the destination");
  n = S::Parts(S::Packing::SIDE_BY_SIDE, 7680, 2160, {4000, 100, 7000, 2000}, {0, 0, 1920, 2160}, p);
  Check(n == 1 && p[0].view == 1 && Near(p[0].source.x1, 160) && Near(p[0].source.x2, 3160) &&
            Near(p[0].source.y1, 100),
        "a zoom within the right eye's half: the part of the right view, in its pixels");
  n = S::Parts(S::Packing::TOP_AND_BOTTOM, 1920, 2160, {0, 1080, 1920, 2160}, {0, 0, 1920, 1080}, p);
  Check(n == 1 && p[0].view == 1 && p[0].y == 1080 && p[0].size.height == 1080 && Near(p[0].source.y1, 0) &&
            Near(p[0].source.y2, 1080),
        "top and bottom: the bottom view");
  n = S::Parts(S::Packing::TOP_AND_BOTTOM, 1920, 2160, {0, 0, 1920, 2160}, {0, 0, 1920, 1080}, p);
  Check(n == 2 && Near(p[0].dest.y2, 540) && Near(p[1].dest.y1, 540),
        "top and bottom shown whole: each view into its half");
  Check(S::Parts(S::Packing::NONE, 1920, 1080, {0, 0, 1920, 1080}, {0, 0, 1920, 1080}, p) == 0 &&
            S::Parts(S::Packing::SIDE_BY_SIDE, 7680, 2160, {0, 0, 0, 2160}, {0, 0, 1920, 2160}, p) == 0,
        "nothing to draw: not packed, or an empty source");

  // --- the place of a view in the window
  {
    S::Rect src{0, 0, 3840, 2160}, dst{0, 0, 1920, 2160};
    Check(S::EyePlace(src, dst, 1920, 2160, 1920, 0) && Near(dst.x1, 1920) && Near(dst.x2, 3840) &&
              Near(src.x2, 3840),
          "side by side (half): the right eye moved to its place in the window");
    S::Rect src2{0, 0, 3840, 2160}, dst2{0, 0, 1920, 1080};
    Check(S::EyePlace(src2, dst2, 1920, 1080, 0, 1125) && Near(dst2.y1, 1125) && Near(dst2.y2, 2205),
          "frame packing: the right eye below the 45 lines between the eyes");
    S::Rect src3{0, 0, 3840, 2160}, dst3{-480, 0, 2400, 2160};
    Check(S::EyePlace(src3, dst3, 1920, 2160, 1920, 0) && Near(dst3.x1, 1920) && Near(dst3.x2, 3840) &&
              Near(src3.x1, 640) && Near(src3.x2, 3200),
          "a zoom past the eye: cut at the eye's edges, not into the other eye, the source by the same part");
    S::Rect src4{0, 0, 100, 100}, dst4{2000, 0, 2100, 100};
    Check(!S::EyePlace(src4, dst4, 1920, 2160, 0, 0), "nothing of it within the eye: nothing to draw");
  }

  // --- a picture of a 2D video where the window is split between the eyes (the GUI side by side or top and bottom,
  // as for AR glasses): Kodi gives the same place for both eyes, in the eye's coordinates; the bridge places it in
  // the eye and moves its copy to the eye Kodi draws
  {
    float sx = -1.0f, sy = -1.0f;
    S::Rect src{0, 0, 3840, 2160}, dst{0, 0, 1920, 1080};
    Check(Plain(M::SPLIT_VERTICAL, V::RIGHT, src, dst, 1920, 1080, 1920, 0, sx, sy) && Near(dst.x1, 0) &&
              Near(dst.x2, 1920) && Near(src.x2, 3840) && Near(sx, 1920) && Near(sy, 0),
          "2D, the window side by side, the right eye: placed as in the left eye, its copy moved 1920 to the right");
    S::Rect src2{0, 0, 3840, 2160}, dst2{0, 0, 1920, 1080};
    Check(Plain(M::SPLIT_VERTICAL, V::LEFT, src2, dst2, 1920, 1080, 0, 0, sx, sy) && Near(dst2.x2, 1920) &&
              Near(sx, 0) && Near(sy, 0),
          "... the left eye: where Kodi places it, not moved");
    S::Rect src3{0, 0, 1920, 1080}, dst3{0, 0, 1920, 1080};
    Check(Plain(M::SPLIT_HORIZONTAL, V::RIGHT, src3, dst3, 1920, 1080, 0, 1125, sx, sy) && Near(dst3.y2, 1080) &&
              Near(sx, 0) && Near(sy, 1125),
          "2D in frame packing, the right eye: moved below the 45 lines between the eyes");
    S::Rect src4{0, 0, 1920, 1080}, dst4{0, 0, 1920, 540};
    Check(Plain(M::INTERLACED, V::RIGHT, src4, dst4, 1920, 540, 0, 540, sx, sy) && Near(dst4.y2, 540) &&
              Near(sy, 540),
          "2D in interlaced 3D drawn top and bottom, the right eye: moved to the bottom half");
    S::Rect src5{0, 0, 3840, 2160}, dst5{-480, 0, 2400, 1080};
    Check(Plain(M::SPLIT_VERTICAL, V::RIGHT, src5, dst5, 1920, 1080, 1920, 0, sx, sy) && Near(dst5.x1, 0) &&
              Near(dst5.x2, 1920) && Near(src5.x1, 640) && Near(src5.x2, 3200) && Near(sx, 1920),
          "a zoomed 2D picture in the right eye: cut at the eye's edges, the source by the same part, then moved");
    S::Rect src6{0, 0, 100, 100}, dst6{2000, 0, 2100, 100};
    Check(!Plain(M::SPLIT_VERTICAL, V::RIGHT, src6, dst6, 1920, 1080, 1920, 0, sx, sy),
          "nothing of a 2D picture within the eye: nothing to draw");
    bool same = true;
    for (const M mode : MODES)
    {
      if (S::SplitsEyes(mode))
        continue;
      for (const V view : {V::OFF, V::LEFT, V::RIGHT})
      {
        S::Rect s{0, 0, 3840, 2160}, d{-480, 0, 4320, 2160};
        same = same && Plain(mode, view, s, d, 1920, 1080, 1920, 1125, sx, sy) && Near(d.x1, -480) &&
               Near(d.x2, 4320) && Near(s.x1, 0) && Near(s.x2, 3840) && Near(sx, 0) && Near(sy, 0);
      }
    }
    S::Rect s7{0, 0, 3840, 2160}, d7{-480, 0, 4320, 2160};
    same = same && Plain(M::SPLIT_VERTICAL, V::OFF, s7, d7, 1920, 1080, 1920, 0, sx, sy) && Near(d7.x2, 4320) &&
           Near(sx, 0) && Near(sy, 0);
    Check(same, "a 2D picture where the window is not split, or the eyes are mixed, or no eye is drawn: placed as "
                "before, not moved");
  }

  // --- the timing of the views of a frame
  Check(S::RoleOf(M::SPLIT_VERTICAL, V::LEFT, 0, 1) == S::Role::FIRST &&
            S::RoleOf(M::SPLIT_VERTICAL, V::RIGHT, 0, 1) == S::Role::LAST &&
            S::RoleOf(M::SPLIT_HORIZONTAL, V::LEFT, 0, 1) == S::Role::FIRST &&
            S::RoleOf(M::SPLIT_HORIZONTAL, V::RIGHT, 0, 1) == S::Role::LAST &&
            S::RoleOf(M::MONO, V::LEFT, 0, 1) == S::Role::ALONE &&
            S::RoleOf(M::OFF, V::OFF, 0, 2) == S::Role::FIRST && S::RoleOf(M::OFF, V::OFF, 1, 2) == S::Role::LAST &&
            S::RoleOf(M::ANAGLYPH_RED_CYAN, V::LEFT, 0, 1) == S::Role::ALONE &&
            S::RoleOf(M::ANAGLYPH_RED_CYAN, V::RIGHT, 0, 1) == S::Role::SKIPPED &&
            S::RoleOf(M::CHECKERBOARD, V::RIGHT, 0, 1) == S::Role::SKIPPED &&
            S::RoleOf(M::INTERLACED, V::LEFT, 0, 1) == S::Role::FIRST &&
            S::RoleOf(M::INTERLACED, V::RIGHT, 0, 1) == S::Role::LAST &&
            S::RoleOf(M::SPLIT_VERTICAL, V::LEFT, 0, 2) == S::Role::FIRST &&
            S::RoleOf(M::SPLIT_VERTICAL, V::LEFT, 1, 2) == S::Role::MIDDLE,
        "the views of a frame timed together: the left eye begins, the right ends; one draw alone; the right eye "
        "skipped where the eyes are mixed");
  Check(S::TimerBegins(S::Role::NONE) && S::TimerEnds(S::Role::NONE) && S::TimerBegins(S::Role::FIRST) &&
            !S::TimerEnds(S::Role::FIRST) && !S::TimerBegins(S::Role::LAST) && S::TimerEnds(S::Role::LAST) &&
            !S::TimerBegins(S::Role::MIDDLE) && !S::TimerEnds(S::Role::MIDDLE),
        "a 2D picture timed as before");

  // --- SDR in BT.2020 or DCI-P3 in 3D (SdrWide.h): the stereo of its facts is a mode that mixes the eyes
  {
    bool ok = true;
    for (const M mode : MODES)
    {
      W::Facts f;
      f.setting = true;
      f.mapped = true;
      f.container = W::Container::BT2020;
      f.display = f.driver = true;
      f.stereo = StereoRefused(mode);
      const bool mixes = S::MixesEyes(mode);
      ok = ok && (W::Check(f) == (mixes ? W::Why::STEREO : W::Why::NONE));
    }
    Check(ok, "SDR in BT.2020 in 3D: in a split 3D mode, in 2D of a 3D video and without a 3D mode it goes out; only "
              "where both eyes are put into one picture it stays BT.709");
  }

  // --- Dolby Vision profile 20 in 3D
  Check(!Kept(20, 0, true) && Kept(20, 0, false) && !Kept(20, 4, false) && !Kept(5, 0, false) &&
            !Kept(8, 1, true),
        "profile 20 with an IPT-PQ-c2 base layer: both views where the bridge rebuilds 3D, one view elsewhere; "
        "profile 20.4 (HLG) and other profiles never kept");
  {
    KODI::MULTIVIEW::Track t;
    t.hevc = true;
    t.allowed = true;
    t.decoder = true;
    t.dvProfile = 20;
    t.dvCompatibility = 0;
    t.rebuiltIn3D = false;
    const bool keptElsewhere = !KODI::MULTIVIEW::TwoViews(t).has_value();
    Check(keptElsewhere, "TwoViews(): profile 20.0 where the bridge cannot rebuild 3D: not two views");
  }

  // --- native output and a window split between the eyes (2.0, issue #50): a 2D picture is drawn in each eye there,
  // which native output cannot do (its one picture went into the left or top eye only); every other mode as before
  {
    bool splitRefused = true, othersTaken = true;
    for (const M mode : MODES)
    {
      const bool split = mode == M::SPLIT_HORIZONTAL || mode == M::SPLIT_VERTICAL || mode == M::INTERLACED;
      if (split)
        splitRefused = splitRefused && !NativeTakes(mode);
      else
        othersTaken = othersTaken && NativeTakes(mode);
    }
    Check(splitRefused, "native output: never where the window is split between the eyes (side by side, top and "
                        "bottom, interlaced drawn top and bottom)");
    Check(othersTaken, "native output: no 3D, mono, and the modes that mix the eyes (a 2D picture drawn whole, once) "
                       "as before");
  }

  // --- the callers in the tree
  const std::string ctx = Read("xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp");
  const std::string ren = Read("xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp");
  const std::string vaapi = Read("xbmc/cores/VideoPlayer/VideoRenderers/HwDecRender/RendererVAAPIGLES.cpp");
  const std::string dmx = Read("xbmc/cores/VideoPlayer/DVDDemuxers/DVDDemuxFFmpeg.cpp");
  const std::string ster = Read("xbmc/windowing/gbm/WinSystemGbmGLESStereo.cpp");
  const std::string mv = Read("xbmc/cores/VideoPlayer/MultiviewChoice.h");
  Check(ctx.find("f.stereo = KODI::UTILS::STEREO3D::MixesEyes(") != std::string::npos,
        "SdrWideFacts(): the stereo of the facts is a mode that mixes the eyes");
  Check(ren.find("else if (KODI::UTILS::STEREO3D::MixesEyes(") != std::string::npos,
        "CheckVideoParameters(): SDR in a wide gamut ends only in a mode that mixes the eyes");
  Check(ctx.find("window->StereoPictureTaken(*picture, !picture->doviBaseIsPicture)") != std::string::npos &&
            ctx.find("KODI::UTILS::STEREO3D::IsStereo(picture->stereoMode) &&\n          "
                     "!window->StereoPictureTaken(*picture, false)") != std::string::npos,
        "WantsConversion() and WantsPlainMapping(): a 3D picture where the bridge takes it");
  Check(ctx.find("stream.interlaced, stereoKept,") != std::string::npos,
        "ConversionTargetOf(): a 3D stream decoded for the bridge where it takes it");
  Check(ctx.find("if (layer.stereo != 0 && m_stereoRole == KODI::UTILS::STEREO3D::Role::NONE)\n    return "
                 "RenderStereoParts(") != std::string::npos &&
            ctx.find("{ return RenderPlainMapping(view, plain, from, to, serial); }") != std::string::npos,
        "RenderDVConversion() and RenderPlainMapping(): a 3D picture a view at a time");
  Check(ctx.find("(!reconstructed &&\n       (m_stereoRole != KODI::UTILS::STEREO3D::Role::NONE ||") != std::string::npos &&
            ctx.find("(mapped || m_stereoRole == KODI::UTILS::STEREO3D::Role::NONE) &&") != std::string::npos,
        "a view of a 3D picture that could not be drawn is never replaced by the picture before (the other eye)");
  Check(ster.find("dvbridge_gl_part_copy_of(&m_stereoParts[parts[i].view], serial,") != std::string::npos &&
            ster.find("S::EyePlace(from, to,") != std::string::npos &&
            ster.find("gfx.StereoCorrection(CPoint(0.0f, 0.0f))") != std::string::npos,
        "RenderStereoParts(): each view copied out (once a picture, by its serial) and placed in the eye Kodi draws");
  {
    // the bridge names each picture by its serial for its renderer, which then takes a view shown again as it holds
    // it (dvbridge_render_set_picture(): the pixels in the dvbridge-render stage stereo3drepeat), and such a picture
    // is not timed as a new one by the step-down
    const std::string dvb = Read("xbmc/cores/VideoPlayer/VideoRenderers/DVBridgeGLES.cpp");
    const std::string name = "dvbridge_render_set_picture(m_renderer, serial);";
    int named = 0;
    for (size_t at = dvb.find(name); at != std::string::npos; at = dvb.find(name, at + 1))
      ++named;
    Check(named == 2 && dvb.find("m_convertDrawnNow = !dvbridge_render_reused(m_renderer);") != std::string::npos &&
              ctx.find("if (reconstructed && m_convDrawnNow)") != std::string::npos,
          "PrepareConversion() and PreparePlain() name the picture by its serial, and a picture shown again is not "
          "timed as a new one");
  }
  {
    // a picture of a 2D video in the eye Kodi draws: the three ways the bridge draws one, each copied there
    const std::string dvb = Read("xbmc/cores/VideoPlayer/VideoRenderers/DVBridgeGLES.cpp");
    int eyes = 0, moved = 0;
    for (size_t at = ctx.find("!PlainPictureEye(from, to, shiftX, shiftY)"); at != std::string::npos;
         at = ctx.find("!PlainPictureEye(from, to, shiftX, shiftY)", at + 1))
      ++eyes;
    for (size_t at = ctx.find("UseLimitedColor(), &area, shiftX, shiftY)"); at != std::string::npos;
         at = ctx.find("UseLimitedColor(), &area, shiftX, shiftY)", at + 1))
      ++moved;
    // (an SDR video sent in HDR10 has its own range, and is copied by the same place: RenderUpscaled())
    if (ctx.find("CopyConversion(into, m_nWidth, m_nHeight, limited, &area, shiftX, shiftY)") != std::string::npos)
      ++moved;
    Check(eyes == 3 && moved == 3 &&
              ster.find("S::PlainEyePlace(gfx.GetStereoMode(), gfx.GetStereoView(), from, to,") != std::string::npos &&
              dvb.find("dvbridge_gl_copy_moved(m_copier, texture, framebuffer, width, height, &place,") !=
                  std::string::npos,
          "RenderDVConversion(), RenderPlainMapping() and RenderUpscaled(): a 2D picture placed in the eye Kodi draws "
          "and its copy moved there");
  }
  {
    // native output ends and starts again with the split of the window (ManageRenderArea(), on every pass, is what
    // CanRenderDVBridge() of both renderers gives: DVBridgeConfigChanged()), the player information says why, and
    // the tunnel's decision tells it in kodi.log
    const std::string vars = Read("addons/skin.estuary/xml/Variables.xml");
    const std::string inc = Read("system/hades/HadesIncludes.xml");
    const std::string reason =
        "<value condition=\"String.IsEqual(Window(Home).Property(hades.dv.reason),split)\">$ADDON[skin.estuary "
        "65200]</value>";
    Check(ren.find("const bool split = !KODI::UTILS::STEREO3D::NativeOutputTakes(\n      "
                   "CServiceBroker::GetWinSystem()->GetGfxContext().GetStereoMode());\n  m_dvGeometryUsable = !split && "
                   "DVGeometry(geometry);") != std::string::npos &&
              ren.find("window->SetDVBridgeSplitKeepsOrdinary(m_dvAsked && split);") != std::string::npos &&
              ren.find("window->SetDVBridgeSplitKeepsOrdinary(false);") != std::string::npos &&
              vaapi.find("return m_dvGeometryUsable;") != std::string::npos,
          "ManageRenderArea(): no native output while the window is split, said to the window and cleared at the end");
    Check(ctx.find("if (!native && reason.empty() && m_dvSplitKeepsOrdinary)\n    reason = \"split\";") !=
                  std::string::npos &&
              vars.find(reason) != std::string::npos && inc.find(reason) != std::string::npos,
          "the player information: the reason \"split\", with its text in both lists");
    Check(ctx.find("(picture.iFlags & DVP_FLAG_INTERLACED) != 0, !picture.stereoMode.empty());\n"
                   "  // Hades: and never while the window is split between the eyes, as a 3D picture\n"
                   "  // (KODI::UTILS::STEREO3D::NativeOutputTakes())\n"
                   "  if (!KODI::UTILS::STEREO3D::NativeOutputTakes(GetGfxContext().GetStereoMode()))\n"
                   "    in.pictureTaken = false;") != std::string::npos,
          "Hdr10TunnelWanted(): the tunnel tells the split window as a format it does not take (3D)");
  }
  Check(ren.find("layer.stereo = StereoPacking();") != std::string::npos &&
            vaapi.find("layer.stereo = StereoPacking();") != std::string::npos,
        "both renderers say the packing of a 3D picture to the bridge");
  Check(dmx.find("track.rebuiltIn3D = winSystem && winSystem->RebuildsDolbyVisionIn3D();") != std::string::npos &&
            mv.find("KeptToOneView(track.dvProfile, track.dvCompatibility, track.rebuiltIn3D)") != std::string::npos,
        "the demuxer asks whether profile 20 can be rebuilt in 3D here");

  std::printf("%d failed\n", g_failures);
  return g_failures ? 1 : 0;
}
