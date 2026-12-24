// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// picturedepth_test.cpp (3.0): the depth of the whole 3D picture (videoplayer.hades3ddepth). Kodi's own code gives the
// place of the picture of each eye (picturedepth_gen.py takes it out of BaseRenderer.cpp) and what a subtitle is moved
// by (OverlayRenderer.cpp); here each eye is drawn with them, pixel by pixel, from a picture whose columns say which
// eye they are of and where they lie, and what the two eyes see is compared: on the whole frame, and in the shape of a
// screen that is not 16:9 (windowing/ScreenShape.h), where the film without its black bars is larger than the eye's part.

#include "cores/VideoPlayer/ContainerCrop.h"
#include "cores/VideoPlayer/VideoRenderers/ActiveAreaZoom.h"
#include "cores/VideoPlayer/VideoRenderers/RenderFlags.h"
#include "cores/VideoPlayer/VideoRenderers/StereoPictureDepth.h"
#include "cores/VideoPlayer/VideoRenderers/SubtitleBars.h"
#include "utils/Geometry.h"
#include "windowing/ScreenShape.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

static int g_failed = 0;
static int g_checks = 0;
static void check(bool ok, const std::string& what)
{
  ++g_checks;
  if (!ok)
  {
    ++g_failed;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

// ------------------------------------------------------------------------------------- what Kodi has around it
#define LOGDEBUG 0
#define LOGINFO 1
struct CLog
{
  template<typename... A>
  static void Log(int, const char*, const A&...)
  {
  }
};
namespace SHAPE = KODI::WINDOWING::SCREEN_SHAPE;
struct RESOLUTION_INFO // (an eye of the output, as CGraphicContext::ResInfo() tells it)
{
  struct
  {
    int left = 0, top = 0, right = 0, bottom = 0;
  } Overscan;
  struct
  {
    float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;
  } guiInsets;
  int iWidth = 0, iHeight = 0, iSubtitles = 0;
  float fPixelRatio = 1.0f;
};
static CRect Seen(const RESOLUTION_INFO& info)
{
  return CRect(static_cast<float>(info.Overscan.left), static_cast<float>(info.Overscan.top),
               static_cast<float>(info.Overscan.right), static_cast<float>(info.Overscan.bottom));
}
struct CGraphicContext
{
  RenderStereoMode mode = RenderStereoMode::OFF;
  RenderStereoView view = RenderStereoView::OFF;
  RESOLUTION_INFO eye;
  SHAPE::Shape shape;
  RenderStereoMode GetStereoMode() { return mode; }
  RenderStereoView GetStereoView() { return view; }
  SHAPE::Shape GetScreenShape() const { return shape; }
  CRect GetViewWindow() const { return Seen(GetResInfo()); }
  CRect GetWholeViewWindow() const { return Seen(eye); }
  RESOLUTION_INFO GetResInfo() const
  {
    RESOLUTION_INFO info = eye;
    SHAPE::Into(info, shape);
    return info;
  }
  bool IsFullScreenVideo() const { return true; }
  bool IsCalibrating() const { return false; }
};
static CGraphicContext g_gfx;
struct Win
{
  CGraphicContext& GetGfxContext() { return g_gfx; }
};
struct CSettings
{
  static constexpr auto SETTING_VIDEOPLAYER_ERRORINASPECT = "videoplayer.errorinaspect";
  int GetInt(const std::string&) const { return 0; }
};
struct CSettingsComponent
{
  CSettings settings;
  CSettings* GetSettings() { return &settings; }
};
static int g_dirty = 0;
struct WindowManager
{
  void MarkDirty() { ++g_dirty; }
};
struct CGUIComponent
{
  WindowManager manager;
  WindowManager& GetWindowManager() { return manager; }
};
struct CServiceBroker
{
  static Win* GetWinSystem()
  {
    static Win w;
    return &w;
  }
  static CSettingsComponent* GetSettingsComponent()
  {
    static CSettingsComponent s;
    return &s;
  }
  static CGUIComponent* GetGUI()
  {
    static CGUIComponent g;
    return &g;
  }
};
static float g_zoom = 1.0f;
struct CDisplaySettings
{
  static CDisplaySettings& GetInstance()
  {
    static CDisplaySettings d;
    return d;
  }
  float GetPixelRatio() const { return 1.0f; }
  float GetZoomAmount() const { return g_zoom; }
  float GetVerticalShift() const { return 0.0f; }
  bool IsNonLinearStretched() const { return false; }
};
namespace MathUtils
{
static int round_int(double x)
{
  return static_cast<int>(std::floor(x + 0.5));
}
} // namespace MathUtils

constexpr int ViewModeNormal = 0;
struct CBaseRenderer
{
  void GetVideoRect(CRect& source, CRect& dest, CRect& view) const;
  void SetPictureDepth(float depth);
  void MoveInDepth();
  void CalcDestRect(float, float, float, float, float, float, float, CRect&);
  void CalcNormalRenderRect(float, float, float, float, float, float, float);
  void ClipRenderRect(float, float, float, float);
  void CutTo(const CRect&);
  void ManageRenderArea();
  bool ZoomToActiveArea(unsigned int, float);
  ACTIVEAREA::Decision FilmForShape(unsigned int, int, int) const;
  bool IntoShape(float) // (native Dolby Vision in that shape, which is for a video in 2D only)
  {
    ++m_askedForNative;
    return false;
  }
  bool LeavesPictureAsItIs() const { return false; }
  float GetAspectRatio() const { return m_sourceFrameRatio; }
  void ReorderDrawPoints() { m_points = m_destRect; }

  unsigned int m_sourceWidth = 0;
  unsigned int m_sourceHeight = 0;
  float m_sourceFrameRatio = 1.0f;
  unsigned int m_renderOrientation = 0;
  unsigned m_iFlags = 0;
  CRect m_points; //!< the corners drawn
  CRect m_destRect;
  CRect m_sourceRect;
  CRect m_viewRect;
  KODI::CONTAINER_CROP::Crop m_crop;
  KODI::CONTAINER_CROP::Crop m_cropShown;
  bool m_alwaysClip = false;
  float m_pictureDepth = 0.0f;
  bool m_movedInDepth = false;
  CRect m_placeSource;
  CRect m_placeDest;
  // ... the shape of the screen, and the bars measured on the picture
  bool m_shaped = false;
  SHAPE::NativeFit m_nativeFit = SHAPE::NativeFit::NONE;
  CRect m_nativeDest;
  int m_askedForNative = 0;
  bool m_barsMeasured = true;
  KODI::SUBTITLES::BARS::CBarsHysteresis m_subtitleBars;
  KODI::SUBTITLES::BARS::CBarsHysteresis m_subtitleBarsTop;
  ACTIVEAREA::Decision m_activeArea;
  bool m_activeAreaMenu = false;
  bool m_activeAreaOn = false;
  struct
  {
    int m_ViewMode = ViewModeNormal;
  } m_videoSettings;
  struct
  {
    bool said = false;
    bool on = false;
    ACTIVEAREA::Area area;
    CRect dest;
    const char* off = nullptr;
  } m_activeAreaLogged;
};
#include "renderer.inc"

struct State
{
  float x = 0.0f;
};
static float SubtitleMove(float m_pictureDepth, const CRect& m_rd)
{
  State state;
#include "overlay.inc"
  return state.x;
}

// ------------------------------------------------------------------------------------------------- the outputs
struct Output
{
  const char* name;
  RenderStereoMode mode;
  int width, height; //!< of an eye
  float pixelRatio;
};
static const Output OUTPUTS[] = {
    {"frame packing 1080p", RenderStereoMode::SPLIT_HORIZONTAL, 1920, 1080, 1.0f},
    {"side by side, half, 2160p", RenderStereoMode::SPLIT_VERTICAL, 1920, 2160, 2.0f},
    {"top and bottom, half, 1080p", RenderStereoMode::SPLIT_HORIZONTAL, 1920, 540, 0.5f},
    {"side by side, whole eyes", RenderStereoMode::SPLIT_VERTICAL, 1920, 1080, 1.0f},
    {"interlaced", RenderStereoMode::INTERLACED, 3840, 2160, 1.0f},
    {"anaglyph", RenderStereoMode::ANAGLYPH_RED_CYAN, 1920, 1080, 1.0f},
};
struct Film
{
  const char* name;
  const char* layout; //!< in Kodi's words
  unsigned int width, height;
  float ratio;
  int bar = 0; //!< rows of black above and under the picture of each eye
};
static const Film FILMS[] = {
    {"side by side, half, 1080p", "left_right", 1920, 1080, 16.0f / 9.0f},
    {"side by side, half, 1080p, the right eye first", "right_left", 1920, 1080, 16.0f / 9.0f},
    {"top and bottom, half, 2160p", "top_bottom", 3840, 2160, 16.0f / 9.0f},
    {"side by side, whole eyes (Blu-ray 3D)", "left_right", 3840, 1080, 16.0f / 9.0f},
    {"side by side, whole eyes, 2.39:1", "left_right", 3840, 804, 1920.0f / 804.0f},
    {"side by side, half, 4:3", "left_right", 1440, 1080, 4.0f / 3.0f},
    {"side by side, whole eyes, 2.39:1 with bars", "left_right", 3840, 1080, 16.0f / 9.0f, 138},
    {"top and bottom, half, 2.39:1 with bars", "top_bottom", 1920, 1080, 16.0f / 9.0f, 69},
};
//! The screens: the whole frame, one as wide as the films of the cinema, one that is not in the middle, and a narrow one
static const SHAPE::Shape SCREENS[] = {{}, SHAPE::ShapeOf(240, 0, 0, 0, 0, 0), SHAPE::ShapeOf(235, 1, 4, 0, 3, 1), SHAPE::ShapeOf(133, 0, 0, 0, 0, 0)};

//! What an eye sees along a row of its screen: the place in the picture of its eye (0 to 1), or -1 where black
static std::vector<double> Row(const CBaseRenderer& r, bool side, bool second, int width)
{
  std::vector<double> row(static_cast<size_t>(width), -1.0);
  const double half = side ? r.m_sourceWidth / 2.0 : r.m_sourceWidth;
  const double begins = side && second ? half : 0.0;
  const double scale = static_cast<double>(r.m_sourceRect.Width()) / static_cast<double>(r.m_points.Width());
  for (int x = 0; x < width; ++x)
  {
    if (x + 0.5 < static_cast<double>(r.m_points.x1) || x + 0.5 > static_cast<double>(r.m_points.x2))
      continue;
    const double at = static_cast<double>(r.m_sourceRect.x1) + (x + 0.5 - static_cast<double>(r.m_points.x1)) * scale;
    // (a column of the other eye would say 2 or more)
    row[static_cast<size_t>(x)] = at < begins || at > begins + half ? 2.0 : (at - begins) / half;
  }
  return row;
}

static std::string ReadSource(const std::string& path)
{
  std::ifstream in(std::string(KODI_TREE) + "/" + path);
  std::stringstream text;
  text << in.rdbuf();
  return text.str();
}

int main()
{
  using namespace KODI::STEREODEPTH;

  int fitted = 0;
  for (const Output& o : OUTPUTS)
    for (const Film& f : FILMS)
      for (int screen = 0; screen < 5; ++screen) // (the fifth: Kodi's own zoom, on the whole frame)
        for (int setting = -PICTURE_DEPTH_LIMIT; setting <= PICTURE_DEPTH_LIMIT; ++setting)
        {
          const SHAPE::Shape shape = screen < 4 ? SCREENS[screen] : SHAPE::Shape{};
          const std::string at = std::string(o.name) + ", " + f.name +
                                 (screen == 4 ? ", zoomed" : screen ? ", screen " + std::to_string(shape.ratio) : "") + ", " +
                                 std::to_string(setting);
          g_zoom = screen == 4 ? 1.3f : 1.0f;
          g_gfx = {};
          g_gfx.mode = o.mode;
          g_gfx.shape = shape;
          g_gfx.eye.iWidth = g_gfx.eye.Overscan.right = o.width;
          g_gfx.eye.iHeight = g_gfx.eye.Overscan.bottom = o.height;
          g_gfx.eye.fPixelRatio = o.pixelRatio;
          CBaseRenderer r;
          KODI::SUBTITLES::BARS::Measure bar;
          bar.height = static_cast<int>(f.height);
          bar.black = bar.across = bar.lit = f.bar;
          bar.edge = f.bar != 0;
          for (int n = 0; n < 24; ++n)
          {
            r.m_subtitleBarsTop.Measured(bar, n * 0.125);
            r.m_subtitleBars.Measured(bar, n * 0.125);
          }
          r.m_sourceWidth = f.width;
          r.m_sourceHeight = f.height;
          r.m_sourceFrameRatio = f.ratio;
          r.m_iFlags = GetFlagsStereoMode(f.layout);
          // (a video in 2D before it was native Dolby Vision, moved into the shape: nothing of that is left)
          r.m_nativeFit = SHAPE::NativeFit::MOVED;
          r.m_nativeDest = CRect(7.0f, 7.0f, 77.0f, 77.0f);
          const bool side = CONF_FLAGS_STEREO_MODE_MASK(r.m_iFlags) == CONF_FLAGS_STEREO_MODE_SBS;
          const bool rightFirst = CONF_FLAGS_STEREO_CADENCE(r.m_iFlags) == CONF_FLAGS_STEREO_CADANCE_RIGHT_LEFT;
          std::vector<double> eyes[2];
          std::vector<double> before[2];
          CRect drawn[2], place[2], source[2];
          float subtitle[2];
          for (int eye = 0; eye < 2; ++eye)
          {
            g_gfx.view = eye == 0 ? RenderStereoView::LEFT : RenderStereoView::RIGHT;
            const bool second = (eye == 1) != rightFirst;
            CRect view;
            r.SetPictureDepth(0.0f);
            r.ManageRenderArea();
            const CRect was = r.m_destRect;
            const CRect wasSource = r.m_sourceRect;
            check(r.m_activeAreaOn == (f.bar != 0 && (shape.ratio == 240 || shape.ratio == 235)),
                  at + ": the film without its bars fills a wide screen, and no other");
            fitted += r.m_activeAreaOn;
            check(screen == 0 || screen == 4 ||
                      (was.x1 >= 0.0f && was.y1 >= 0.0f && was.x2 <= static_cast<float>(o.width) &&
                       was.y2 <= static_cast<float>(o.height)),
                  at + ": what goes past the screen is not drawn over the other eye");
            before[eye] = Row(r, side, second, o.width);
            r.GetVideoRect(source[eye], place[eye], view);
            check(!r.m_movedInDepth && source[eye] == wasSource && place[eye] == was && r.m_points == was,
                  at + ": with 0 the place is Kodi's own");
            r.SetPictureDepth(PictureDepth(setting));
            r.ManageRenderArea();
            r.GetVideoRect(source[eye], place[eye], view);
            check(source[eye] == wasSource && place[eye] == was, at + ": the place told is the one without the depth");
            check(r.m_points == r.m_destRect, at + ": what is drawn is what was computed");
            check(r.m_sourceRect.y1 == wasSource.y1 && r.m_sourceRect.y2 == wasSource.y2 && r.m_destRect.y1 == was.y1 &&
                      r.m_destRect.y2 == was.y2,
                  at + ": the rows stay as they are");
            drawn[eye] = r.m_destRect;
            subtitle[eye] = SubtitleMove(PictureDepth(setting), place[eye]);
            eyes[eye] = Row(r, side, second, o.width);
          }
          check(r.m_askedForNative == 0 && r.m_nativeFit == SHAPE::NativeFit::NONE,
                at + ": the place of native Dolby Vision in 2D is not for a film in 3D");
          // the move, by the definition: a crossed disparity of so many thousandths, half to each eye
          const double width = static_cast<double>(place[0].Width());
          const long move = std::lround(setting / 1000.0 * 0.5 * width);
          const long cut = std::labs(move);
          check(drawn[0] == drawn[1], at + ": the same frame for both eyes");
          check(std::fabs(static_cast<double>(drawn[0].x1 - place[0].x1) - static_cast<double>(cut)) < 0.01 &&
                    std::fabs(static_cast<double>(place[0].x2 - drawn[0].x2) - static_cast<double>(cut)) < 0.01,
                at + ": a strip of half the move at each side");
          check(static_cast<double>(cut) <= 0.0101 * width + 0.5, at + ": of a hundredth of the width at most");
          check(std::lround(subtitle[0]) == move && std::lround(subtitle[1]) == -move,
                at + ": the subtitles go where the picture of their eye goes");
          // each pixel of each eye: what lay `move` to its left (the left eye) or to its right (the right one)
          int wrong = 0, black = 0, other = 0;
          double worst = 0.0;
          for (int eye = 0; eye < 2; ++eye)
            for (int x = 0; x < o.width; ++x)
            {
              const double now = eyes[eye][static_cast<size_t>(x)];
              const bool inFrame = x + 0.5 > static_cast<double>(drawn[0].x1) && x + 0.5 < static_cast<double>(drawn[0].x2);
              if (now < 0.0)
              {
                black += inFrame;
                continue;
              }
              wrong += !inFrame;
              other += now > 1.0;
              const long from = x - (eye == 0 ? move : -move);
              if (from >= 0 && from < o.width)
              {
                const double was = before[eye][static_cast<size_t>(from)];
                if (was < 0.0)
                  ++wrong; // (nothing was there: a picture made up)
                else
                  worst = std::max(worst, std::fabs(now - was) * width);
              }
            }
          check(black == 0, at + ": no black inside the frame");
          check(wrong == 0, at + ": nothing outside it, nothing made up");
          check(other == 0, at + ": no column of the other eye");
          check(worst < 0.02, at + ": each eye sees its own picture moved by whole pixels (" + std::to_string(worst) + ")");
        }
  g_zoom = 1.0f;
  check(fitted == static_cast<int>(std::size(OUTPUTS)) * 2 * 2 * 2 * (2 * PICTURE_DEPTH_LIMIT + 1),
        "the films with bars were fitted in the two wide screens");

  // one eye alone, or none told: nothing moves
  for (const auto& [mode, view] : {std::pair{RenderStereoMode::MONO, RenderStereoView::LEFT},
                                   std::pair{RenderStereoMode::OFF, RenderStereoView::OFF},
                                   std::pair{RenderStereoMode::SPLIT_VERTICAL, RenderStereoView::OFF}})
    check(EyeMove(mode, view, 0.02f, 1920.0f) == 0.0f, "a picture that both eyes see is not moved");

  // the sign: nearer is a thing seen more to the right by the left eye
  check(EyeMove(RenderStereoMode::SPLIT_VERTICAL, RenderStereoView::LEFT, PictureDepth(10), 1920.0f) == 10.0f &&
            EyeMove(RenderStereoMode::SPLIT_VERTICAL, RenderStereoView::RIGHT, PictureDepth(10), 1920.0f) == -10.0f,
        "10 brings the picture nearer: 10 pixels of 1920 to the right in the left eye, to the left in the right one");
  check(PictureDepth(1000) == PictureDepth(PICTURE_DEPTH_LIMIT) && PictureDepth(-1000) == -PictureDepth(PICTURE_DEPTH_LIMIT),
        "a value out of the limits is held to them");

  // a change is drawn at once, also with the video paused; none is, none
  {
    CBaseRenderer r;
    g_dirty = 0;
    r.SetPictureDepth(0.0f);
    check(g_dirty == 0, "0, as always: the window is not drawn again for it");
    r.SetPictureDepth(0.01f);
    r.SetPictureDepth(0.01f);
    check(g_dirty == 1, "a change: the window is drawn again, once");
  }

  // the setting and its caller, as text
  const std::string settings = ReadSource("system/settings/settings.xml");
  const std::string limit = std::to_string(PICTURE_DEPTH_LIMIT);
  const size_t begins = settings.find("<setting id=\"videoplayer.hades3ddepth\"");
  const std::string own =
      begins == std::string::npos ? "" : settings.substr(begins, settings.find("</setting>", begins) - begins);
  check(own.find("<default>0</default>") != std::string::npos &&
            own.find("<minimum>-" + limit + "</minimum>") != std::string::npos &&
            own.find("<step>1</step>") != std::string::npos &&
            own.find("<maximum>" + limit + "</maximum>") != std::string::npos,
        "the setting is 0 by default and has the limits of the code");
  const std::string manager = ReadSource("xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp");
  check(manager.find("      facts.stereoVideo ? PictureDepth(") != std::string::npos &&
            manager.find("m_pRenderer->SetPictureDepth(facts.pictureDepth);") <
                manager.find("m_overlays.SetPictureDepth(facts.pictureDepth);"),
        "only a 3D video is moved, and its subtitles are told the same");

  std::printf("%d checks\n%d failed\n", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
