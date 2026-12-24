// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// Hades (3.0): the eyes of a 3D output swapped (the action StereoSwapEyes), for glasses that take one eye for the other
// as they are turned on; and a film whose own two views are the wrong way round ("Invert stereoscopic 3D mode").
//
// The code of the tree itself, taken out by swapeyes_gen.py and compiled here with stand-ins for what is around it:
//   - the place of each view (CGraphicContext::StereoCorrection(), SetStereoView()): in frame packing (one eye above
//     the other, with the lines between them), side by side, top and bottom and interlaced (drawn top and bottom), the
//     viewport and the scissor box of a view are, with the eyes swapped, those of the other view, and without, those
//     of before this existed; without 3D and in 2D of a 3D video, nothing moves;
//   - the colours of an anaglyph (CRenderSystemGLES::SetStereoMode()): those of the other eye;
//   - a frame of two passes (StereoViews.h): each view still draws its own half of the film, its own side of the depth
//     of a subtitle and of a menu; what the left eye was given goes, whole, to the right one, and the other way round,
//     for each layout of the film and of the output;
//   - the action (CStereoscopicsManager::SwapEyes()): swapped, then not, said each time, and all of the frame drawn
//     again; while nothing is shown in 3D, said so and nothing changed;
//   - the picture that the bridge holds for a place (CDVBridgeGLES::PrepareConversion(), PreparePlain()): never taken
//     for the one of the other eye, as it was with the video paused; and still taken for the same picture again;
//   - "Invert stereoscopic 3D mode" (CVideoPlayerVideo): each layout the other way round, whether the user, the file or
//     the decoder gave it; off, the layout of before.
// Prints a FAIL line for each failed check, then "<n> checks" and "<n> failed".
#include "cores/VideoPlayer/StereoEyeSize.h"
#include "guilib/StereoOutputChoice.h"
#include "rendering/RenderSystemTypes.h"
#include "rendering/StereoViews.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <stack>
#include <string>
#include <string_view>
#include <vector>

namespace
{
int failures = 0;
int checks = 0;
void check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}
using M = RenderStereoMode;
using V = RenderStereoView;

// ------------------------------------------------------------------------- stand-ins of what the code taken out uses
struct CPoint
{
  float x{0.0f};
  float y{0.0f};
};
struct CRect
{
  CRect() = default;
  CRect(float a, float b, float c, float d) : x1(a), y1(b), x2(c), y2(d) {}
  CRect(const CPoint& a, const CPoint& b) : x1(a.x), y1(a.y), x2(b.x), y2(b.y) {}
  CPoint P1() const { return {x1, y1}; }
  CPoint P2() const { return {x2, y2}; }
  bool operator==(const CRect&) const = default;
  float x1{0.0f};
  float y1{0.0f};
  float x2{0.0f};
  float y2{0.0f};
};
struct RESOLUTION_INFO
{
  int iWidth{0};
  int iHeight{0};
  int iBlanking{0};
};

// the colours that are written (glColorMask()), as the last call left them
std::array<bool, 4> g_mask{};
constexpr bool GL_TRUE = true;
constexpr bool GL_FALSE = false;
void glColorMask(bool r, bool g, bool b, bool a)
{
  g_mask = {r, g, b, a};
}

struct CRenderSystemBase
{
  void SetStereoMode(M mode, V view)
  {
    m_stereoMode = mode;
    m_stereoView = view;
  }
  M m_stereoMode{M::OFF};
  V m_stereoView{V::OFF};
};
struct CRenderSystemGLES : CRenderSystemBase
{
  void SetStereoMode(RenderStereoMode mode, RenderStereoView view)
  {
#include "colours.inc"
  }
  void SetViewPort(const CRect& r) { viewport = r; }
  void SetScissors(const CRect& r) { scissors = r; }
  bool DrawsInterlacedAsTopAndBottom() const { return true; }
  bool m_bRenderCreated{true};
  CRect viewport;
  CRect scissors;
};
CRenderSystemGLES g_render;

bool InterlacedAsTopAndBottom()
{
  return g_render.DrawsInterlacedAsTopAndBottom();
}
struct CServiceBroker;
} // namespace

class CGraphicContext
{
public:
  CPoint StereoCorrection(const CPoint& point) const;
  CRect StereoCorrection(const CRect& rect) const
  {
    return CRect(StereoCorrection(rect.P1()), StereoCorrection(rect.P2()));
  }
  void SetStereoView(RenderStereoView view);
  RESOLUTION_INFO GetResInfo() const { return m_info; }
  M GetStereoMode() const { return m_stereoMode; }
  void SetEyesSwapped(bool swapped) { m_eyesSwapped = swapped; }
  bool EyesSwapped() const { return m_eyesSwapped; }

  RESOLUTION_INFO m_info;
  int m_iScreenWidth{0};
  int m_iScreenHeight{0};
  V m_stereoView{V::OFF};
  M m_stereoMode{M::OFF};
  std::atomic<bool> m_eyesSwapped{false};
  bool m_guiDepthApplied{false};
  std::stack<CRect> m_viewStack;
};

namespace
{
CGraphicContext g_gfx;
int g_dirty = 0;
struct WindowManager
{
  void MarkDirty() { ++g_dirty; }
};
struct CGUIComponent
{
  WindowManager& GetWindowManager() { return manager; }
  WindowManager manager;
};
CGUIComponent g_gui;
struct Strings
{
  std::string Get(uint32_t id) const { return "#" + std::to_string(id); }
};
struct Resources
{
  Strings& GetLocalizeStrings() { return strings; }
  Strings strings;
};
Resources g_resources;
struct WinSystem
{
  CGraphicContext& GetGfxContext() { return g_gfx; }
};
WinSystem g_window;
struct CServiceBroker
{
  static CRenderSystemGLES* GetRenderSystem() { return &g_render; }
  static CGUIComponent* GetGUI() { return &g_gui; }
  static Resources& GetResourcesComponent() { return g_resources; }
  static WinSystem* GetWinSystem() { return &g_window; }
};
std::vector<std::string> g_told;
struct CGUIDialogKaiToast
{
  enum Kind
  {
    Info
  };
  static void QueueNotification(Kind, const std::string& caption, const std::string& text)
  {
    g_told.push_back(caption + " " + text);
  }
};
struct CLog
{
  template<typename... Args>
  static void Log(Args&&...)
  {
  }
};
constexpr int LOGINFO = 1;
} // namespace

CPoint CGraphicContext::StereoCorrection(const CPoint& point) const
{
#include "place.inc"
}
void CGraphicContext::SetStereoView(RenderStereoView view)
{
#include "view.inc"
}
struct CStereoscopicsManager
{
  void SwapEyes();
};
void CStereoscopicsManager::SwapEyes()
{
#include "swap.inc"
}

namespace
{
// ------------------------------------------------------------------------------------------------ the outputs in 3D
struct Output
{
  const char* name;
  M mode;
  RESOLUTION_INFO eye; // one eye, as GetResInfo() gives it
  float dx; // where the right eye lies from the left one
  float dy;
};
const Output OUTPUTS[] = {
    {"frame packing 1080p", M::SPLIT_HORIZONTAL, {1920, 1080, 45}, 0, 1125},
    {"frame packing 720p", M::SPLIT_HORIZONTAL, {1280, 720, 30}, 0, 750},
    {"side by side 2160p", M::SPLIT_VERTICAL, {1920, 2160, 0}, 1920, 0},
    {"side by side, each eye whole", M::SPLIT_VERTICAL, {1920, 1080, 0}, 1920, 0},
    {"top and bottom 2160p", M::SPLIT_HORIZONTAL, {3840, 1080, 0}, 0, 1080},
    {"interlaced 1080p", M::INTERLACED, {1920, 540, 0}, 0, 540},
};
struct Colours
{
  const char* name;
  M mode;
  std::array<bool, 4> left;
  std::array<bool, 4> right;
};
const Colours ANAGLYPHS[] = {
    {"red and cyan", M::ANAGLYPH_RED_CYAN, {true, false, false, true}, {false, true, true, true}},
    {"green and magenta", M::ANAGLYPH_GREEN_MAGENTA, {false, true, false, true}, {true, false, true, true}},
    {"yellow and blue", M::ANAGLYPH_YELLOW_BLUE, {true, true, false, true}, {false, false, true, true}},
};
constexpr std::array<bool, 4> ALL{true, true, true, true};

void Set(M mode, const RESOLUTION_INFO& eye, bool swapped)
{
  g_gfx.m_stereoMode = mode;
  g_gfx.m_info = eye;
  g_gfx.m_iScreenWidth = eye.iWidth;
  g_gfx.m_iScreenHeight = eye.iHeight;
  g_gfx.SetEyesSwapped(swapped);
}

CRect At(const Output& o, bool second)
{
  const float w = static_cast<float>(o.eye.iWidth);
  const float h = static_cast<float>(o.eye.iHeight);
  return second ? CRect(o.dx, o.dy, o.dx + w, o.dy + h) : CRect(0, 0, w, h);
}

void Places()
{
  for (const Output& o : OUTPUTS)
    for (const bool swapped : {false, true})
      for (const V view : {V::OFF, V::LEFT, V::RIGHT})
      {
        Set(o.mode, o.eye, swapped);
        g_gfx.SetStereoView(view);
        const bool second = view == (swapped ? V::LEFT : V::RIGHT);
        const std::string what = std::string(o.name) + (swapped ? ", swapped" : "") + ", view " +
                                 std::to_string(static_cast<int>(view));
        check(g_render.viewport == At(o, second), what + ": the place of the view");
        check(g_render.scissors == At(o, second), what + ": the box that is drawn in");
        check(g_mask == ALL, what + ": every colour");
        const CPoint corner = g_gfx.StereoCorrection(CPoint{0.0f, 0.0f});
        check(corner.x == At(o, second).x1 && corner.y == At(o, second).y1, what + ": the corner of the bridge");
      }
  // no 3D, and a 3D video shown in 2D: nothing moves
  for (const M mode : {M::OFF, M::MONO})
    for (const bool swapped : {false, true})
      for (const V view : {V::OFF, V::LEFT, V::RIGHT})
      {
        Set(mode, {1920, 1080, 0}, swapped);
        g_gfx.SetStereoView(view);
        check(g_render.viewport == CRect(0, 0, 1920, 1080) && g_mask == ALL, "without two eyes nothing moves");
      }
  for (const Colours& a : ANAGLYPHS)
    for (const bool swapped : {false, true})
    {
      Set(a.mode, {1920, 1080, 0}, swapped);
      g_gfx.SetStereoView(V::LEFT);
      check(g_mask == (swapped ? a.right : a.left), std::string(a.name) + ": the colours of the left view");
      g_gfx.SetStereoView(V::RIGHT);
      check(g_mask == (swapped ? a.left : a.right), std::string(a.name) + ": the colours of the right view");
      check(g_render.viewport == CRect(0, 0, 1920, 1080), std::string(a.name) + ": over the whole picture");
      g_gfx.SetStereoView(V::OFF);
      check(g_mask == ALL, std::string(a.name) + ": every colour after the eyes");
    }
}

// ------------------------------------------------------------------------------------ what each place of a frame gets
struct Seen
{
  std::string film; // the half of the picture
  int subtitle{0}; // the side that it is shifted to
  int menu{0};
  bool operator==(const Seen&) const = default;
};
// the half that CBaseRenderer::ManageRenderArea() takes for a view, of a video of this layout
std::string HalfOf(std::string_view layout, V view)
{
  const bool right = (view == V::RIGHT) != (layout == "right_left" || layout == "bottom_top");
  return right ? "second half" : "first half";
}
// what the film calls the picture of an eye: the view that the layout says is in that half
std::map<std::string, Seen> Frame(std::string_view layout, M mode)
{
  std::map<std::string, Seen> places;
  KODI::RENDERING::STEREO_VIEWS::ForEachView(
      mode, [](V view) { g_gfx.SetStereoView(view); },
      [&]
      {
        const V view = g_gfx.m_stereoView;
        const CRect& at = g_render.viewport;
        const std::string place = std::to_string(static_cast<int>(at.x1)) + "," + std::to_string(static_cast<int>(at.y1)) +
                                  (g_mask[0] ? "r" : "") + (g_mask[1] ? "g" : "") + (g_mask[2] ? "b" : "");
        // (CRenderer::SubtitleDepth(), CGraphicContext::ApplyGuiDepthOverVideo(): by the view)
        const int side = view == V::LEFT ? 1 : -1;
        places[place] = {HalfOf(layout, view), side, side};
      });
  return places;
}

void Frames()
{
  std::vector<std::pair<std::string, std::pair<M, RESOLUTION_INFO>>> outputs;
  for (const Output& o : OUTPUTS)
    outputs.push_back({o.name, {o.mode, o.eye}});
  for (const Colours& a : ANAGLYPHS)
    outputs.push_back({a.name, {a.mode, {1920, 1080, 0}}});
  for (const auto& [name, output] : outputs)
    for (const std::string_view layout : {"left_right", "right_left", "top_bottom", "bottom_top"})
    {
      Set(output.first, output.second, false);
      const auto before = Frame(layout, output.first);
      Set(output.first, output.second, true);
      const auto after = Frame(layout, output.first);
      const std::string what = name + ", " + std::string(layout);
      check(before.size() == 2 && after.size() == 2, what + ": two places");
      if (before.size() != 2 || after.size() != 2)
        continue;
      check(before.begin()->first == after.begin()->first && before.rbegin()->first == after.rbegin()->first,
            what + ": the same two places");
      check(before.begin()->second == after.rbegin()->second && before.rbegin()->second == after.begin()->second,
            what + ": each eye is given all that the other one had: the film, the subtitles and the menus");
      check(before.begin()->second != before.rbegin()->second, what + ": which is another picture");
    }
}

// ------------------------------------------------------------------------------------------------------- the action
void Action()
{
  CStereoscopicsManager manager;
  const auto press = [&]
  {
    g_told.clear();
    g_dirty = 0;
    manager.SwapEyes();
  };
  for (const Output& o : OUTPUTS)
  {
    Set(o.mode, o.eye, false);
    press();
    check(g_gfx.EyesSwapped() && g_dirty == 1 && g_told == std::vector<std::string>{"#36501 #66961"},
          std::string(o.name) + ": pressed, the eyes are swapped, the whole frame is drawn again, and it is said");
    press();
    check(!g_gfx.EyesSwapped() && g_dirty == 1 && g_told == std::vector<std::string>{"#36501 #66962"},
          std::string(o.name) + ": pressed again, they are as before, and it is said");
  }
  for (const M mode : {M::OFF, M::MONO})
    for (const bool swapped : {false, true})
    {
      Set(mode, {1920, 1080, 0}, swapped);
      press();
      check(g_gfx.EyesSwapped() == swapped && g_dirty == 0 && g_told == std::vector<std::string>{"#36501 #66963"},
            "without two eyes on the screen nothing changes, and it is said");
    }
}

// ----------------------------------------------------------------------------- the picture that the bridge holds
struct dvbridge_view
{
  int dst_x{0};
  int dst_y{0};
  bool operator==(const dvbridge_view&) const = default;
};
bool SameView(const dvbridge_view& a, const dvbridge_view& b)
{
  return a == b;
}
struct Base
{
  int view{0};
};
struct Held
{
  unsigned int m_convertSerial{0};
  dvbridge_view m_convertAsked{};
  int m_convertAskedEye{0};
  int m_convertAskedWidth{0};
  int m_convertAskedHeight{0};
  bool Rebuilt(const Base& base, const dvbridge_view& view, unsigned int serial, int width, int height)
  {
#include "rebuilt.inc"
#include "rebuilt_kept.inc"
    return again;
  }
  bool Plain(const Base& base, const dvbridge_view& view, unsigned int serial, int width, int height)
  {
#include "plain.inc"
#include "plain_kept.inc"
    return again;
  }
};
void HeldPicture()
{
  for (const bool plain : {false, true})
  {
    Held held;
    const auto draw = [&](int eye, int x, unsigned int serial)
    { return plain ? held.Plain({eye}, {x, 0}, serial, 3840, 2160) : held.Rebuilt({eye}, {x, 0}, serial, 3840, 2160); };
    const std::string what = plain ? "mapped: " : "rebuilt: ";
    // a 2D video, whole: shown again, held
    check(!draw(0, 0, 7) && draw(0, 0, 7) && !draw(0, 0, 8), what + "a whole picture shown again is held");
    // a 3D one, paused: each eye in its place, then with the eyes swapped
    check(!draw(1, 0, 9) && !draw(2, 1920, 9), what + "the two eyes of a picture");
    check(!draw(1, 1920, 9), what + "the left eye in the place that holds the right one is drawn");
    check(!draw(2, 0, 9), what + "and the right eye in the place of the left one");
    check(draw(2, 0, 9), what + "the same eye in the same place is held");
  }
  std::ifstream in(std::string(KODI_TREE) + "/xbmc/windowing/gbm/WinSystemGbmGLESStereo.cpp");
  std::stringstream text;
  text << in.rdbuf();
  check(text.str().find("    part.view = parts[i].view + 1;\n") != std::string::npos,
        "a view given to the bridge says which one it is");
}

// ------------------------------------------------------------------------------------ a film with its eyes inverted
struct Settings
{
  int m_StereoMode{0};
  bool m_StereoInvert{false};
};
struct Info
{
  const Settings& GetVideoSettings() const { return settings; }
  Settings settings;
};
enum class StreamHdrType
{
  HDR_TYPE_NONE,
  HDR_TYPE_DOLBYVISION
};
struct Picture
{
  std::string stereoMode;
  StreamHdrType hdrType{StreamHdrType::HDR_TYPE_NONE};
};
struct Hints
{
  std::string stereo_mode;
};
std::string Layout(const std::string& decoder, const std::string& file, M user, bool invert, bool dolbyVision = false)
{
  Info m_processInfo;
  m_processInfo.settings = {static_cast<int>(user), invert};
  Picture m_picture{decoder, dolbyVision ? StreamHdrType::HDR_TYPE_DOLBYVISION : StreamHdrType::HDR_TYPE_NONE};
  const Hints m_hints{file};
#include "layout.inc"
  return m_picture.stereoMode;
}
void Inverted()
{
  const std::vector<std::pair<std::string, std::string>> pairs{
      {"left_right", "right_left"},           {"right_left", "left_right"},
      {"top_bottom", "bottom_top"},           {"bottom_top", "top_bottom"},
      {"block_lr", "block_rl"},               {"block_rl", "block_lr"},
      {"checkerboard_lr", "checkerboard_rl"}, {"row_interleaved_rl", "row_interleaved_lr"},
      {"col_interleaved_lr", "col_interleaved_rl"}};
  for (const auto& [layout, other] : pairs)
  {
    check(KODI::STEREO_EYE::Inverted(layout) == other, layout + ": the other way round");
    check(KODI::STEREO_EYE::Inverted(other) == layout, layout + ": and back");
    // (MVC and MV-HEVC: the decoder gives it; side by side by its name or its file)
    check(Layout(layout, "", M::OFF, true) == other, layout + " of the decoder, inverted");
    check(Layout("", layout, M::OFF, true) == other, layout + " of the file, inverted");
    check(Layout(layout, "", M::OFF, false) == layout, layout + " of the decoder, not inverted");
    check(Layout("", layout, M::OFF, false) == layout, layout + " of the file, not inverted");
  }
  check(Layout("", "", M::SPLIT_VERTICAL, true) == "right_left", "side by side by hand, inverted");
  check(Layout("", "", M::SPLIT_HORIZONTAL, true) == "bottom_top", "top and bottom by hand, inverted");
  check(Layout("", "", M::SPLIT_VERTICAL, false) == "left_right", "side by side by hand");
  check(Layout("", "", M::SPLIT_HORIZONTAL, false) == "top_bottom", "top and bottom by hand");
  // (3.0) MV-HEVC in Dolby Vision, one eye of it on the screen: the one that its metadata are of
  g_gfx.m_stereoMode = M::MONO;
  check(Layout("", "block_lr", M::OFF, true, true) == "block_lr", "Dolby Vision, one eye: that of its metadata");
  check(Layout("", "block_lr", M::OFF, true) == "block_rl", "HDR10, one eye: the other one");
  g_gfx.m_stereoMode = M::HARDWAREBASED;
  check(Layout("", "block_lr", M::OFF, true, true) == "block_rl", "Dolby Vision in 3D: the other way round");
  g_gfx.m_stereoMode = M::OFF;
  for (const char* flat : {"", "mono"})
    for (const bool invert : {false, true})
    {
      check(Layout("", flat, M::OFF, invert).empty(), "a 2D file has no layout");
      check(Layout(flat, "", M::OFF, invert) == flat, "a 2D picture of the decoder stays so");
    }
}
} // namespace

// (3.0) whether a 3D video that starts is going to be shown in 3D, before its mode is set
void Starts()
{
  using KODI::GUILIB::STEREO_OUTPUT::StartsIn3D;
  check(StartsIn3D(M::OFF, 1, M::AUTO, true) && StartsIn3D(M::OFF, 1, M::SPLIT_VERTICAL, false),
        "the preferred mode, set by itself");
  check(!StartsIn3D(M::OFF, 1, M::MONO, true) && !StartsIn3D(M::OFF, 2, M::AUTO, true), "in 2D by the settings");
  check(!StartsIn3D(M::OFF, 0, M::AUTO, true) && !StartsIn3D(M::OFF, 100, M::AUTO, true),
        "not known until the user answers, nor where nothing is changed");
  check(StartsIn3D(M::SPLIT_VERTICAL, 0, M::AUTO, true) && StartsIn3D(M::SPLIT_HORIZONTAL, 100, M::AUTO, true),
        "the mode that there is, while it is asked");
  check(StartsIn3D(M::SPLIT_VERTICAL, 2, M::MONO, false) && !StartsIn3D(M::MONO, 1, M::AUTO, false),
        "3D that stays from one video to the next is as it was");
  check(!StartsIn3D(M::SPLIT_VERTICAL, 2, M::AUTO, true), "3D of the video before ends with it");
}

int main()
{
  Places();
  Starts();
  Frames();
  Action();
  HeldPicture();
  Inverted();
  std::printf("%d checks\n%d failed\n", checks, failures);
  return failures ? 1 : 0;
}
