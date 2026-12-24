/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * LibreELEC Hades: host test of the shape of the user's screen (windowing/ScreenShape.h, 3.0): with none, the frame and the
 * calibration as they are; with one, the part of the frame that is seen, for a whole frame and for each eye of 3D, with
 * the edges one by one and the menus in their proportions; and the film in it (VideoRenderers/ActiveAreaZoom.h and
 * SubtitleBars.h): whole always, pixel by pixel where its picture is already as wide as the screen, and with the subtitles
 * that were burnt into its bars.
 *   g++ -std=c++20 -Wall -Wextra -Werror -I <kodi>/xbmc -o t screen_shape_test.cpp <kodi>/xbmc/.../ActiveAreaZoom.cpp && ./t
 */
#include "cores/VideoPlayer/VideoRenderers/ActiveAreaZoom.h"
#include "cores/VideoPlayer/VideoRenderers/SubtitleBars.h"
#include "windowing/ScreenShape.h"

#include <cmath>
#include <cstdio>
#include <string>

using namespace KODI::WINDOWING::SCREEN_SHAPE;
namespace AREA = ACTIVEAREA;
namespace BARS = KODI::SUBTITLES::BARS;

static int g_checks = 0, g_failures = 0;
static void Check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

struct Info // (the part of RESOLUTION_INFO that this reads and writes)
{
  struct
  {
    int left = 0, top = 0, right = 0, bottom = 0;
  } Overscan;
  struct
  {
    float left = 0, top = 0, right = 0, bottom = 0;
  } guiInsets;
  int iWidth = 0, iHeight = 0, iSubtitles = 0;
  float fPixelRatio = 1.0f;
};

static Info Frame(int width, int height, float pixel = 1.0f)
{
  Info i;
  i.iWidth = i.Overscan.right = width;
  i.iHeight = i.Overscan.bottom = height;
  i.iSubtitles = height * 965 / 1000;
  i.fPixelRatio = pixel;
  return i;
}
static bool Seen(const Info& i, int left, int top, int right, int bottom)
{
  return i.Overscan.left == left && i.Overscan.top == top && i.Overscan.right == right && i.Overscan.bottom == bottom;
}

// CBaseRenderer::CalcDestRect() with nothing of the user's: a picture of that ratio whole in the view
static CRect Whole(const CRect& view, double ratio)
{
  double w = view.Width(), h = w / ratio;
  if (h > view.Height())
  {
    h = view.Height();
    w = h * ratio;
  }
  const double x = view.x1 + (view.Width() - w) / 2, y = view.y1 + (view.Height() - h) / 2;
  return CRect(static_cast<float>(x), static_cast<float>(y), static_cast<float>(x + w), static_cast<float>(y + h));
}

static BARS::Measure Bar(int black, int across, int lit, bool edge = true)
{
  BARS::Measure m;
  m.height = 2160;
  m.black = black;
  m.across = across;
  m.lit = lit;
  m.edge = edge;
  return m;
}

int main()
{
  // ---- the part of the frame
  Info i = Frame(3840, 2160);
  Check(!Into(i, Shape{}) && Seen(i, 0, 0, 3840, 2160) && i.iSubtitles == 2084 && i.guiInsets.left == 0.0f,
        "with no shape, the frame as it is");
  Check(Into(i, ShapeOf(240, 0, 0, 0, 0, 0)) && Seen(i, 0, 280, 3840, 1880), "2.40:1 in the middle of 3840x2160");
  Check(std::abs(i.guiInsets.left - (3840.0f - 1600.0f * 16 / 9) / 2) < 0.01f && i.guiInsets.top == 0.0f,
        "the menus stay 16:9, at its centre");
  Check(i.iSubtitles <= 1880 && i.iSubtitles > 280, "the line of the subtitles is on the screen");
  i = Frame(3840, 2160);
  Check(Into(i, ShapeOf(240, 1, 0, 0, 0, 0)) && Seen(i, 0, 0, 3840, 1600), "... at the top");
  i = Frame(3840, 2160);
  Check(Into(i, ShapeOf(240, 2, 0, 0, 0, 0)) && Seen(i, 0, 560, 3840, 2160), "... at the bottom");
  i = Frame(3840, 2160);
  Check(Into(i, ShapeOf(0, 0, 5, 0, 1, 2.5)) && Seen(i, 38, 108, 3744, 2160), "each edge by itself");
  i = Frame(3840, 2160);
  Into(i, ShapeOf(240, 0, 10, 0, 0, 0));
  Check(Seen(i, 0, 388, 3840, 1988), "the shape goes in what the edges leave");
  i = Frame(1920, 2160, 2.0f); // (one eye of 3D side by side: half as many pixels, each twice as wide)
  Check(Into(i, ShapeOf(240, 0, 0, 0, 0, 0)) && Seen(i, 0, 280, 1920, 1880), "an eye of side by side sees the same part");
  i = Frame(3840, 1080, 0.5f);
  Check(Into(i, ShapeOf(240, 0, 0, 0, 0, 0)) && Seen(i, 0, 140, 3840, 940), "... and one of top and bottom");
  i = Frame(3840, 2160);
  Check(Into(i, ShapeOf(133, 0, 0, 0, 0, 0)) && i.Overscan.left == 484 && i.Overscan.right == 3356 && i.Overscan.top == 0 &&
            i.guiInsets.left == 0.0f && i.guiInsets.top > 270.0f,
        "a screen narrower than the frame: its sides, and the menus with room above and below");
  i = Frame(3840, 2160);
  i.Overscan = {40, 20, 3800, 2140};
  Info was = i;
  Check(Into(i, ShapeOf(240, 0, 0, 0, 0, 0)) && i.Overscan.left == 40 && i.Overscan.right == 3800 && i.Overscan.top >= 20 &&
            i.Overscan.bottom <= 2140 && std::abs((i.Overscan.right - i.Overscan.left) / 2.4 - (i.Overscan.bottom - i.Overscan.top)) < 2,
        "Kodi's calibration goes first");
  Check(!Into(was, ShapeOf(99, 0, 0, 0, 0, 0)) && !Into(was, ShapeOf(1240, 0, 0, 0, 0, 0)) && Seen(was, 40, 20, 3800, 2140),
        "a shape that is none leaves the frame");
  i = Frame(24, 24);
  Check(!Into(i, ShapeOf(400, 0, 0, 0, 0, 0)) && Seen(i, 0, 0, 24, 24), "a frame that a shape leaves nothing of stays");
  const Shape all = ShapeOf(400, 2, 15, 14.9, 0.1, 99);
  Check(all.right == MAX_EDGE && Unpack(Pack(all)) == all && Unpack(Pack(Shape{})) == Shape{} && Pack(Shape{}) == 0,
        "each value within its limits, and the same after one word");

  // ---- the area of the film
  const AREA::Decision none;
  AREA::Decision d = AREA::ForShape(none, 3840, 2160, -1, -1);
  Check(!d.Zoom() && d.asked && d.byShape && AREA::WhyOf(d.why, nullptr) == AREA::Why::NO_BARS, "bars not known yet: the picture whole");
  d = AREA::ForShape(none, 3840, 2160, 0, 0);
  Check(!d.Zoom() && AREA::WhyOf(d.why, nullptr) == AREA::Why::WHOLE, "a picture without bars is whole");
  d = AREA::ForShape(none, 3840, 2160, 280, 280);
  Check(d.Zoom() && d.area == AREA::Area{0, 280, 3840, 1880}, "the bars measured leave the area");
  d = AREA::ForShape(none, 3840, 2160, 280, 40);
  Check(d.area == AREA::Area{0, 280, 3840, 2120}, "... and what is burnt into one of them");
  d = AREA::ForShape(none, 3840, 2160, 900, 900);
  Check(!d.Zoom() && AREA::WhyOf(d.why, nullptr) == AREA::Why::SMALL, "a picture that is almost all black is whole");
  AREA::Decision l5;
  l5.asked = l5.told = true;
  l5.width = 3840;
  l5.height = 2160;
  l5.area = {0, 276, 3840, 1884};
  l5.how = "x";
  d = AREA::ForShape(l5, 3840, 2160, -1, -1);
  Check(d.Zoom() && d.area == l5.area, "the area of the metadata, before anything is measured");
  d = AREA::ForShape(l5, 3840, 2160, 300, 60);
  Check(d.area == AREA::Area{0, 276, 3840, 2100}, "... with the picture that shows in the bars it says");
  l5.area = {0, 0, 3840, 2160};
  l5.why = AREA::OFF_WHOLE;
  d = AREA::ForShape(l5, 3840, 2160, 280, 280);
  Check(!d.Zoom(), "metadata that opened to the whole picture are told");
  l5.told = false;
  d = AREA::ForShape(l5, 3840, 2160, 280, 280);
  Check(d.Zoom(), "... and that never said another area are not");

  // ---- the bars, with what is burnt into them
  BARS::CBarsHysteresis bars;
  for (int n = 0; n < 24; ++n)
    bars.Measured(Bar(280, 280, 280), n * 0.125);
  Check(bars.Now().rows == 280 && bars.Free() == 280, "a clean bar is free");
  bars.Measured(Bar(60, 280, 60, false), 3.0);
  Check(bars.Free() == 280, "one measurement with something lit in it moves nothing");
  bars.Measured(Bar(60, 280, 62, false), 3.125);
  Check(bars.Now().rows == 280 && bars.Free() == 60 - 21, "a subtitle in the bar is of the film, with a little room under it");
  for (int n = 0; n < 24; ++n)
    bars.Measured(Bar(280, 280, 280), 4.0 + n * 0.125);
  Check(bars.Free() == 60 - 21, "... and the film does not grow when it goes");
  bars.Reset();
  Check(bars.Free() == 0, "another video starts again");

  // ---- the film in the screen
  Info scope = Frame(3840, 2160);
  Into(scope, ShapeOf(240, 0, 0, 0, 0, 0));
  const CRect view(static_cast<float>(scope.Overscan.left), static_cast<float>(scope.Overscan.top),
                   static_cast<float>(scope.Overscan.right), static_cast<float>(scope.Overscan.bottom));
  CRect dest;
  d = AREA::ForShape(none, 3840, 2160, 280, 280);
  Check(AREA::PlaceForArea(Whole(view, 2.4), Whole(view, 16.0 / 9), 3840, 2160, d.area, dest) &&
            dest == CRect(0, 0, 3840, 2160),
        "a film as wide as the screen is drawn pixel by pixel, where it was");
  d = AREA::ForShape(none, 1920, 1080, 0, 0);
  Check(!AREA::PlaceForArea(Whole(view, 16.0 / 9), Whole(view, 16.0 / 9), 1920, 1080, d.area, dest),
        "a film without bars has Kodi's own place, whole in the screen");
  bool whole = true;
  for (int shape = 185; shape <= 276; ++shape)
    for (int film = 185; film <= 276; film += 3)
    {
      Info s = Frame(3840, 2160);
      Into(s, ShapeOf(shape, shape % 3, 0, 0, 0, 0));
      const CRect v(static_cast<float>(s.Overscan.left), static_cast<float>(s.Overscan.top),
                    static_cast<float>(s.Overscan.right), static_cast<float>(s.Overscan.bottom));
      const int bar = 2 * static_cast<int>((2160 - 384000.0 / film) / 4);
      const auto z = AREA::ForShape(none, 3840, 2160, bar, bar);
      const double ratio = static_cast<double>(z.area.Width()) / z.area.Height();
      if (!AREA::PlaceForArea(AREA::AsWide(Whole(v, ratio), v, ratio, z.area.Height()), Whole(v, 16.0 / 9), 3840, 2160, z.area, dest))
        continue;
      const double scale = dest.Height() / 2160.0;
      const double top = dest.y1 + z.area.y1 * scale, bottom = dest.y1 + z.area.y2 * scale;
      const double left = dest.x1, right = dest.x2;
      if (top < v.y1 - 2.0 * scale - 1.0 || bottom > v.y2 + 2.0 * scale + 1.0 || left < v.x1 - 1.0 || right > v.x2 + 1.0 ||
          (bottom - top < v.Height() - 6.0 && right - left < v.Width() - 6.0))
      {
        whole = false;
        std::printf("  %d in %d: %.1f-%.1f x %.1f-%.1f in %.0f-%.0f x %.0f-%.0f\n", film, shape, left, right, top, bottom,
                    v.x1, v.x2, v.y1, v.y2);
      }
    }
  Check(whole, "every film whole in every screen, as large as it can be");
  std::printf(g_failures ? "FAILED: %d of %d\n" : "PASSED: %d failed of %d\n", g_failures, g_checks);
  return g_failures ? 1 : 0;
}
