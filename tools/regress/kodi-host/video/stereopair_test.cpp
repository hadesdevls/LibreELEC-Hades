/*
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 *  A picture subtitle of a side-by-side film, two copies of a line, on a display that is set to 3D by hand: the picture
 *  goes to it as the file has it, and each eye is given one half of it. Whatever size the user chose, each copy stays in
 *  the same place of its half, and in it. With the code of the subtitle decoder and of the renderer (stereopair_gen.py).
 */
#include "cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlayCodecFFmpegUtils.h"
#include "cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlayImage.h"
#include "cores/VideoPlayer/DVDCodecs/Overlay/DVDOverlayStereoUtils.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace KODI::VIDEO::SUBTITLES;

static int failures = 0, checks = 0;
static void Check(const std::string& what, bool ok)
{
  ++checks;
  if (!ok)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
  }
}

#undef PIXEL_ASHIFT
#define PIXEL_ASHIFT 24
#undef LOGDEBUG
#define LOGDEBUG 0
struct CLog
{
  template<class... A>
  static void Log(int, const char*, A&&...)
  {
  }
};
static std::string videoLayout;
static RenderStereoMode output = RenderStereoMode::OFF;
struct Services
{
  Services& GetDataCacheCore() { return *this; }
  std::string GetVideoStereoMode() { return videoLayout; }
  Services* GetWinSystem() { return this; }
  Services* operator->() { return this; }
  Services& GetGfxContext() { return *this; }
  RenderStereoMode GetStereoMode() { return output; }
};
struct CServiceBroker
{
  static Services GetDataCacheCore() { return {}; }
  static Services* GetWinSystem()
  {
    static Services s;
    return &s;
  }
};
#define GetDataCacheCore() GetDataCacheCore().GetDataCacheCore()

struct Codec
{
  std::shared_ptr<CDVDOverlay> m_pendingOverlay;
  int m_SubtitleIndex{0};
  bool m_loggedStereoSplit{false};
  std::shared_ptr<CDVDOverlay> Take(std::shared_ptr<CDVDOverlayImage> overlay);
};
#include "stereopair_codec.h"

struct CRect
{
  float x1{0}, y1{0}, x2{0}, y2{0};
  float Width() const { return x2 - x1; }
  float Height() const { return y2 - y1; }
};
struct SRenderState
{
  float x, y, width, height;
};
struct COverlay
{
  enum EPosition
  {
    POSITION_ABSOLUTE,
    POSITION_ABSOLUTE_SCREEN,
    POSITION_RELATIVE
  } m_pos{POSITION_ABSOLUTE};
  bool m_isBitmapSubtitle{true};
  bool m_halfOfPair{false};
  struct
  {
    float left{0}, top{0}, right{0}, bottom{0};
  } m_contentInset;
};
struct CRenderer
{
  int m_bitmapZoomPerc{100};
  CRect m_rv, m_rd;
  bool line{true};
  bool IsLineOfText() const { return line; }
  static CRect GetContentRect(const COverlay& o, const SRenderState& state);
  void Zoom(COverlay* o, SRenderState& state);
};
#include "stereopair_zoom.h"

constexpr int W = 1920, H = 1080;
// a line of text of that width in each half, at that place of it
static std::shared_ptr<CDVDOverlayImage> Line(int x, int width, bool topBottom = false)
{
  auto o = std::make_shared<CDVDOverlayImage>();
  o->palette = {0, 0xff808080, 0xffffffff};
  o->palette.resize(256);
  o->x = x;
  o->y = topBottom ? 420 : 950;
  o->width = topBottom ? width : W / 2 + width;
  o->height = topBottom ? H / 2 + 40 : 40;
  o->linesize = o->width;
  o->source_width = W;
  o->source_height = H;
  o->pixels.assign(static_cast<size_t>(o->linesize) * o->height, 0);
  for (int copy = 0; copy < 2; ++copy)
    for (int y = 0; y < 40; ++y)
      for (int i = 0; i < width; ++i)
      {
        const bool ink = (i * 7 / width + y / 9) % 3 != 0 || i < 3 || i >= width - 3;
        const size_t at = static_cast<size_t>(y + (topBottom ? copy * H / 2 : 0)) * o->linesize + i +
                          (topBottom ? 0 : copy * W / 2);
        o->pixels[at] = ink ? 2 : 0;
      }
  o->SetBitmapSubtitle(true);
  return o;
}

// the text of a picture, in pixels of it (as MeasureContentInset() finds it)
struct Text
{
  int x1, y1, x2, y2;
};
static Text Find(const CDVDOverlayImage& o)
{
  Text t{o.width, o.height, 0, 0};
  for (int y = 0; y < o.height; ++y)
    for (int x = 0; x < o.width; ++x)
      if (o.pixels[static_cast<size_t>(y) * o.linesize + x])
        t = {std::min(t.x1, x), std::min(t.y1, y), std::max(t.x2, x + 1), std::max(t.y2, y + 1)};
  return t;
}

int main()
{
  for (const char* const layout : {"left_right", "right_left"})
    for (const int width : {300, 700, 940})
      for (const int zoom : {50, 80, 100, 130, 200})
        for (const float screen : {1.0f, 2.0f})
        {
          const std::string at = std::string(" (") + layout + ", a line of " + std::to_string(width) + ", at " +
                                 std::to_string(zoom) + " %, " + std::to_string(static_cast<int>(screen * W)) + ")";
          videoLayout = layout;
          output = RenderStereoMode::OFF;
          Codec codec;
          const int x = (W / 2 - width) / 2 + 7;
          const auto first = std::dynamic_pointer_cast<CDVDOverlayImage>(codec.Take(Line(x, width)));
          const auto second = std::dynamic_pointer_cast<CDVDOverlayImage>(codec.m_pendingOverlay);
          Check("the two copies are two pictures" + at, first && second && first != second);
          if (!first || !second)
            continue;
          Check("each is shown whatever the eye, in its place of the whole picture" + at,
                ShouldRenderStereoOverlay(first->m_stereoView, RenderStereoView::OFF, layout) &&
                    ShouldRenderStereoOverlay(second->m_stereoView, RenderStereoView::OFF, layout) &&
                    first->source_width == W && second->source_width == W && first->source_height == H &&
                    first->x + Find(*first).x1 == x && second->x + Find(*second).x1 == x + W / 2 &&
                    first->x + Find(*first).x2 == x + width && first->x + first->width <= W / 2 &&
                    second->x >= W / 2 && first->y == 950 && second->y == 950);
          CRenderer r;
          r.m_bitmapZoomPerc = zoom;
          r.m_rv = r.m_rd = {0, 0, W * screen, H * screen};
          CRect drawn[2];
          int n = 0;
          for (const auto& o : {first, second})
          {
            COverlay c;
            c.m_halfOfPair = o->m_halfOfPair;
            const Text t = Find(*o);
            const auto w = static_cast<float>(o->width), h = static_cast<float>(o->height);
            c.m_contentInset = {t.x1 / w, t.y1 / h, (w - t.x2) / w, (h - t.y2) / h};
            SRenderState s{o->x * screen, o->y * screen, o->width * screen, o->height * screen};
            r.Zoom(&c, s);
            drawn[n++] = CRenderer::GetContentRect(c, s);
          }
          const float half = W * screen / 2;
          const auto near = [](float a, float b) { return std::fabs(a - b) < 0.1f; };
          Check("each eye has it in the same place" + at,
                near(drawn[0].x1 + half, drawn[1].x1) && near(drawn[0].x2 + half, drawn[1].x2) &&
                    near(drawn[0].y1, drawn[1].y1) && near(drawn[0].y2, drawn[1].y2));
          Check("none reaches into the half of the other eye" + at,
                drawn[0].x2 <= half + 14.1f * screen && drawn[1].x1 >= half - 14.1f * screen);
          const float wanted = std::min(width * screen * zoom / 100.0f, std::max(half, width * screen));
          Check("it has the size chosen, as far as its half goes" + at, std::fabs(drawn[0].Width() - wanted) < 0.5f);
        }
  {
    // the eyes given apart by Kodi: as before, each in the coordinates of its eye
    videoLayout = "left_right";
    output = RenderStereoMode::SPLIT_VERTICAL;
    Codec codec;
    const auto left = std::dynamic_pointer_cast<CDVDOverlayImage>(codec.Take(Line(200, 500)));
    const auto right = std::dynamic_pointer_cast<CDVDOverlayImage>(codec.m_pendingOverlay);
    Check("with the output in 3D, one picture for each eye",
          left && right && left->m_stereoView == DVDOverlayStereoView::LEFT &&
              right->m_stereoView == DVDOverlayStereoView::RIGHT && left->source_width == W / 2 &&
              left->x + Find(*left).x1 == 200 && right->x + Find(*right).x1 == 200 && !left->m_halfOfPair && !right->m_halfOfPair);
  }
  {
    // top and bottom, and a film that is not in 3D: as the file has it
    output = RenderStereoMode::OFF;
    for (const char* const layout : {"top_bottom", "mono", ""})
    {
      videoLayout = layout;
      Codec codec;
      const auto line = Line(200, 500, videoLayout == "top_bottom");
      Check(std::string("nothing is taken apart in \"") + layout + "\"",
            codec.Take(line) == line && !codec.m_pendingOverlay && !line->m_halfOfPair);
    }
    // a line that is not in both halves is one picture
    videoLayout = "left_right";
    Codec codec;
    auto one = Line(200, 500);
    for (int y = 0; y < one->height; ++y)
      std::fill_n(one->pixels.begin() + static_cast<long>(y) * one->linesize + W / 2, 500, uint8_t{0});
    Check("a line in one half alone stays whole", codec.Take(one) == one && !codec.m_pendingOverlay);
  }
  std::printf("STEREO PAIR %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures != 0;
}
