/*
 * Copyright (C) 2026 Hades
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The room of the speakers moves over the video, and the rest of the GUI is not drawn again for it: only its part of the
 * FBO is (CGUIWindowManager::OnlyThisPart(), BeginGuiComposite()). Whatever else happens in between, what the FBO holds
 * after a frame is what the GUI looks like. On the code of the tree, with an FBO of 16 x 9 numbers.
 *
 * And a pass that runs for a control that has nothing on the screen (its region has no size) draws nothing and leaves the
 * GUI that there is over the video (GuiPassDraws()): the FBO was emptied for it, and an open menu was not seen any more over
 * a film in Dolby Vision (issue 99).
 */

#include "guilib/DirtyRegion.h"
#include "guilib/DirtyRegionAging.h"
#include "windowing/gbm/DVGuiReuse.h"

#include <array>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <memory>
#include <mutex>
#include <random>
#include <new>
#include <string>
#include <utility>
#include <vector>

#define HAS_GLES 1
#define HAVE_DVBRIDGE 1

namespace
{
int checks{0}, failed{0};
void Check(bool ok, const std::string& what)
{
  ++checks;
  if (ok)
    return;
  ++failed;
  printf("FAIL: %s\n", what.c_str());
}

constexpr int WIDE = 16, HIGH = 9;
using Picture = std::array<int, WIDE * HIGH>;
const CRect ROOM(8, 2, 14, 7), WHOLE(0, 0, WIDE, HIGH);

template<typename F>
void Each(const CRect& in, F&& f)
{
  for (int y = static_cast<int>(in.y1); y < static_cast<int>(in.y2); ++y)
    for (int x = static_cast<int>(in.x1); x < static_cast<int>(in.x2); ++x)
      f(static_cast<size_t>(y * WIDE + x));
}

//! What the GUI looks like, what the FBO holds of it, and where it can be drawn
Picture looks{}, fbo{};
CRect box = WHOLE;
int drawn{0}, passes{0}, elements{0};
bool reusable{true};
int age{2}; //!< of the window's buffer, as the driver says it
int eye{0};
bool rests{false}; //!< the frames go out and do nothing else (CGuiRest): a change needs one alone
//! What is drawn of the FBO: all of it, or the half of an eye of a 3D output
CRect Seen()
{
  return eye == 0 ? WHOLE : eye == 1 ? CRect(0, 0, WIDE / 2, HIGH) : CRect(WIDE / 2, 0, WIDE, HIGH);
}
bool native{true}; //!< Dolby Vision goes out by itself, or HDR10 in the window's buffer
CRect moved; //!< ... what the room says when it is asked
void glClearColor(float, float, float, float)
{
}
void glClear(int)
{
  Each(box, [](size_t i) { fbo[i] = 0; });
}
constexpr int GL_COLOR_BUFFER_BIT = 0;

// ---- what the code of the tree asks for
struct Messenger
{
  bool IsProcessThread() const { return true; }
};
struct Gfx : std::recursive_mutex
{
  RenderStereoView GetStereoView() const { return static_cast<RenderStereoView>(eye); }
  int GetRenderOrder() const { return 0; }
  void SetRenderOrder(int) {}
  void SetScissors(const CRect& rect) { (box = rect).Intersect(Seen()); }
  void ResetScissors() { box = Seen(); }
  int GetResInfo() const { return 0; }
  void SetRenderingResolution(int, bool) {}
};
using CGraphicContext = Gfx;
struct CSingleExit
{
  explicit CSingleExit(Gfx&) {}
};
struct Advanced
{
  bool m_guiVisualizeDirtyRegions{false};
  int m_guiAlgorithmDirtyRegions{3};
};
struct Settings
{
  std::shared_ptr<Advanced> advanced{std::make_shared<Advanced>()};
  std::shared_ptr<Advanced> GetAdvancedSettings() const { return advanced; }
};
struct CGUIWindowManager;
struct Gui
{
  CGUIWindowManager* manager;
  CGUIWindowManager& GetWindowManager() const { return *manager; }
};
struct Fbo
{
  int bound{0};
  bool BeginRender() { return ++bound; }
  void EndRender() { --bound; }
  bool IsValid() const { return true; }
  bool IsBound() const { return true; }
};
struct Handover
{
  bool HoldsOutput() const { return native; }
};
struct Screen
{
  Gfx gfx;
  CRect m_guiPart;
  Fbo m_guiFbo;
  bool m_guiFboClean{true}, m_guiFboDrawing{false}, m_guiPassDrew{false}, m_guiPassFoundNothing{false};
  bool m_guiWillRender{false}, m_guiReusing{false}, m_guiBackDrawn{false}, m_guiSeen{false}, m_tilesUse{false}, m_dvMenus{false}, m_dvMenusTarget{false};
  bool m_guiVideoNow{false}, m_guiVideoLast{false}, m_dvGuiRetry{false}, m_compositeShader{true};
  unsigned int m_guiPassElements{0};
  unsigned m_guiGen{1};
  int m_guiFboWidth{0}, m_guiFboHeight{HIGH};
  Handover m_outputHandover;
  bool BridgeDraws() const { return m_outputHandover.HoldsOutput(); }
  KODI::WINDOWING::GBM::CDVGuiReuse m_dvGuiReuse;
  bool composited{false}; //!< the FBO went over the picture in this frame
  bool m_dvFrame{false}, waits{false}; //!< a frame of the menus in Dolby Vision has its picture; a screenshot waits
  int prepared{0};
  bool FrameCaptured() const { return waits; }
  bool DVMenusPrepare()
  {
    ++prepared;
    return m_dvFrame = true;
  }
  unsigned int GetGUIElementCount() const { return static_cast<unsigned int>(elements); }
  bool GuiPassDraws();
  void CompositeGui();
  Gfx& GetGfxContext() { return gfx; }
  int GetBufferAge() const { return age; }
  bool GuiRests() const { return rests; }
  void SetDirtyRegions(const CDirtyRegionList&) {}
  CRect GetGuiPart() const { return m_guiPart; }
  bool GuiPassReusable() const { return reusable; }
  void SetScissors(const CRect& rect) { box = rect; }
  void ResetScissors() { box = WHOLE; }
  void ClearWhole(int, int, float, float, float, float) { fbo.fill(0); }
  static constexpr int width = WIDE, height = HIGH;
  void Begin(bool guiWillRender);
  void Ends();
};
Screen screen;
Gui* theGui{nullptr};
struct CServiceBroker
{
  static Messenger* GetAppMessenger()
  {
    static Messenger all;
    return &all;
  }
  static Screen* GetWinSystem() { return &screen; }
  static Settings* GetSettingsComponent()
  {
    static Settings all;
    return &all;
  }
  static Gui* GetGUI() { return theGui; }
};
struct CGUIHadesRoomControl
{
  static CRect Tick() { return std::exchange(moved, CRect{}); }
};
struct CGUITexture
{
  static void DrawQuad(const CRect&, unsigned) {}
};
struct Tracker
{
  CDirtyRegionList all;
  bool fresh{false};
  void MarkDirtyRegion(const CDirtyRegion& region)
  {
    if (region.IsEmpty())
      return;
    all.push_back(region);
    fresh = true;
  }
  bool TakeFresh() { return std::exchange(fresh, false); }
  void CleanMarkedRegions(int oldest)
  {
    std::erase_if(all, [oldest](CDirtyRegion& region) { return region.UpdateAge() > oldest; });
  }
  CDirtyRegionList GetDirtyRegions(int oldest) const
  {
    CDirtyRegionList now;
    for (const CDirtyRegion& region : all)
      if (region.GetAge() <= oldest)
        now.push_back(region);
    return now;
  }
  const CDirtyRegionList& GetMarkedRegions() const { return all; }
};
struct CGUIWindow
{
  bool IsDialogRunning() const { return false; }
  void MarkDirtyRegion() {}
  void DoRender() {}
};
//! What is over the film alone, where a second display has the menus: all of the FBO
struct CGUIWindowFullScreen
{
  static void DrawFilm()
  {
    Each(WHOLE, [](size_t i) { fbo[i] += looks[i]; });
    ++elements;
    drawn += WIDE * HIGH;
  }
};
constexpr int MAX_BUFFER_AGE = 3, DIRTYREGION_SOLVER_FILL_VIEWPORT_ALWAYS = 0, DIRTYREGION_SOLVER_FILL_VIEWPORT_ON_CHANGE = 3;
using RENDER_ORDER = int;
constexpr int RENDER_ORDER_ALL_BACK_TO_FRONT = 0, WINDOW_SCREENSAVER_DIM = 0, WINDOW_HADES_DARK = 1;
} // namespace
namespace KODI::GUILIB
{
struct CFilmAlone // (no second display here)
{
  static bool Is() { return false; }
  static void Mark() {}
  static void Drawn() {}
};
} // namespace KODI::GUILIB
namespace
{
struct CGUIWindowManager
{
  CDirtyRegionList m_dirtyregions;
  Tracker m_tracker;
  bool m_presentedFrame{false}, m_changed{false};
  std::vector<CGUIWindow*> m_activeDialogs;
#include "members.inc"
  int GetActiveWindow() const { return 0; }
  CGUIWindow* GetWindow(int) const { return nullptr; }
  bool FilmDimmed() const { return false; }
  void ProcessEnds();
  void MarkDirty() { MarkDirty(WHOLE); }
  void MarkDirty(const CRect& rect);
  void RenderFilm() const;
  bool Render();
  //! All that is seen of the GUI, inside the box; elements: how many of them
  void RenderPass()
  {
    ++passes;
    Each(box,
         [](size_t i)
         {
           if (looks[i])
           {
             fbo[i] = looks[i];
             ++elements;
           }
           ++drawn;
         });
  }
};
#include "manager.inc"
#include "system.inc"

struct Kodi
{
  CGUIWindowManager manager;
  Gui gui{&manager};
  Kodi()
  {
    theGui = &gui;
    screen.~Screen();
    new (&screen) Screen;
    looks.fill(0);
    fbo.fill(0);
    display.fill(0);
    box = WHOLE;
    reusable = native = true;
    rests = false;
    age = 2;
  }
  //! Something that has nothing on the screen asks to be drawn
  void Asks(float x = 3, float y = 4) { m_said.emplace_back(CRect(x, y, x, y)); }
  //! Something changes, that its window says while it is processed
  void Changes(const CRect& where, int to)
  {
    Each(where, [to](size_t i) { looks[i] = to; });
    m_said.emplace_back(where);
  }
  //! ... or that somebody marks at another time
  void Marked(const CRect& where, int to)
  {
    Each(where, [to](size_t i) { looks[i] = to; });
    manager.MarkDirty(where);
  }
  void Moves(int to)
  {
    Each(ROOM, [to](size_t i) { looks[i] = to; });
    moved = ROOM;
  }
  //! A frame of a film, as CApplication::Render() makes it (or of the menus alone). \return how much of the FBO was drawn
  int Frame(bool leftOut = false, bool film = true, int eyes = 1, bool alone = false)
  {
    using KODI::WINDOWING::GBM::CDVGuiReuse;
    drawn = elements = 0;
    manager.m_dirtyregions = std::exchange(m_said, {});
    manager.ProcessEnds();
    screen.composited = false;
    screen.Begin(!leftOut);
    bool rendered = false;
    if (!leftOut && alone)
    {
      manager.RenderFilm();
      rendered = true;
    }
    else if (!leftOut)
      for (eye = eyes == 1 ? 0 : 1; eye <= (eyes == 1 ? 0 : 2); ++eye)
      {
        box = Seen();
        rendered |= manager.Render();
      }
    eye = 0;
    box = WHOLE;
    screen.Ends();
    // RenderEx(), and the picture of the film
    screen.m_guiVideoNow = film;
    screen.CompositeGui();
    counted = CDVGuiReuse::CountsAsFrame(rendered, screen.m_guiReusing);
    // PresentRender()
    presented = CDVGuiReuse::Presents(rendered, std::exchange(screen.m_guiBackDrawn, false)) || (native && film);
    if (presented)
      display = screen.composited ? fbo : Picture{};
    return drawn;
  }
  CDirtyRegionList m_said;
  Picture display{}; //!< what is over the film on the television
  bool counted{false}, presented{false};
  bool Shown() const { return display == looks; }
};
bool Same()
{
  return fbo == looks;
}
constexpr int ROOMS = 30, ALL = WIDE * HIGH;
} // namespace

int main()
{
  {
    Kodi kodi;
    kodi.Changes(WHOLE, 5);
    Check(kodi.Frame() == ALL && Same(), "the first time, all of it is drawn");
    kodi.Moves(6);
    Check(kodi.Frame() == ROOMS && Same(), "the room moves, and it alone is drawn");
    kodi.Moves(7);
    kodi.Changes({1, 1, 3, 2}, 8);
    Check(kodi.Frame() == ALL && Same(), "with something else, all of it");
    kodi.Moves(8);
    Check(kodi.Frame() == ROOMS && Same(), "and it alone again");
    kodi.Marked({0, 0, 2, 2}, 9);
    kodi.Moves(10);
    Check(kodi.Frame() == ALL && Same(), "what somebody marked between two frames is something else too");
    kodi.Moves(11);
    kodi.Frame(true);
    Check(!Same(), "a pass that is left out draws nothing");
    kodi.Moves(12);
    Check(kodi.Frame() == ROOMS && Same(), "... and the next one draws what is left");
    kodi.Changes({1, 1, 3, 2}, 13);
    kodi.Frame(true);
    kodi.Moves(14);
    Check(kodi.Frame() == ALL && Same(), "... all of it, if something else had changed");
    reusable = false;
    kodi.Moves(15);
    Check(kodi.Frame() == ALL && Same(), "where the FBO does not have the rest, all of it");
    reusable = true;
    Each(ROOM, [](size_t i) { looks[i] = 0; });
    moved = ROOM;
    Check(kodi.Frame() == ROOMS && Same() && !screen.m_guiFboClean, "nothing seen in the room, and the rest is there");
    kodi.Changes(WHOLE, 0);
    Check(kodi.Frame() == ALL && Same() && screen.m_guiFboClean, "nothing seen at all, and there is nothing to put over the video");
    kodi.Moves(16);
    Check(kodi.Frame() == ALL && Same(), "from nothing, all of it");
    kodi.Moves(17);
    kodi.Asks();
    Check(kodi.Frame() == ROOMS && Same(), "what has nothing on the screen is nothing else that changed");
  }
  // an open menu, and in it something that has nothing on the screen and asks to be drawn again and again
  for (const bool out : {true, false})
    for (const int old : {0, 1, 2, 3, 4})
    {
      const std::string where =
          std::string(out ? "Dolby Vision" : "HDR10") + ", a buffer of age " + std::to_string(old) + ": ";
      Kodi kodi;
      native = out;
      age = old;
      kodi.Changes(WHOLE, 5);
      kodi.Frame();
      Check(kodi.Shown(), where + "the menu opens over the film");
      bool stays = true, still = true, frames = true;
      // (what changed is drawn again into the buffers that are older than it)
      for (int frame = 0; frame < 6; ++frame)
      {
        kodi.Asks();
        kodi.Frame();
        stays &= kodi.Shown() && Same();
      }
      screen.m_dvGuiReuse.Line(0);
      const unsigned content = screen.m_guiGen;
      for (int frame = 0; frame < 40; ++frame)
      {
        kodi.Asks();
        still &= kodi.Frame() == (old ? 0 : ALL);
        stays &= kodi.Shown() && Same();
        frames &= kodi.presented && kodi.counted;
      }
      Check(stays, where + "the menu stays");
      Check(still, where + "nothing is drawn for what has nothing on the screen");
      Check(frames, where + "and the frames of the film go out, and count");
      Check(old == 0 || screen.m_guiGen == content, where + "what is known of where the menu is stays good");
      Check(screen.m_guiFbo.bound == 0, where + "the FBO is left as it is taken");
      if (old)
      {
        const std::string line = screen.m_dvGuiReuse.HdrLine();
        const std::string span = screen.m_dvGuiReuse.Line(0);
        Check(span == "; 40 GUI passes left out" && line.empty(), where + "and the log says so: " + span + line);
      }
      kodi.Changes({1, 1, 3, 2}, 8);
      Check(kodi.Frame() == ALL && kodi.Shown() && screen.m_guiGen > content, where + "a change of the menu is drawn");
      // the menus with no film under them: a television that shows a still picture is sent nothing
      native = false;
      for (int frame = 0; frame < 6; ++frame)
      {
        kodi.Asks();
        kodi.Frame(false, false);
      }
      kodi.Asks();
      kodi.Frame(false, false);
      Check(kodi.Shown() && Same() && kodi.presented == (old == 0) && kodi.counted == (old == 0),
            where + "without a film, nothing is sent for it");
      kodi.Asks();
      kodi.Frame();
      Check(kodi.Shown() && kodi.presented && kodi.counted, where + "and the film comes back with its menu");
      // a new FBO has what the memory of the GPU had
      native = out;
      screen.m_guiFboWidth = 0;
      fbo.fill(99);
      kodi.Asks();
      Check(kodi.Frame() == ALL && kodi.Shown(), where + "a new FBO is drawn whole by whatever pass");
      screen.m_guiFboWidth = 0;
      fbo.fill(99);
      kodi.Frame(true);
      Check(kodi.display == Picture{}, where + "... and holds nothing where that was left out");
      Check(kodi.Frame() == ALL && kodi.Shown(), where + "... until the next one");
      // the eyes of a 3D output
      kodi.Changes({1, 1, 3, 2}, 9);
      Check(kodi.Frame(false, true, 2) == ALL && kodi.Shown(), where + "both eyes are drawn whole");
      for (int frame = 0; frame < 6; ++frame)
        kodi.Frame(false, true, 2);
      kodi.Asks();
      Check(kodi.Frame(false, true, 2) == (old ? 0 : ALL) && kodi.Shown(), where + "... or neither");
      // the film alone, with the menus on a second display
      kodi.Changes(WHOLE, 3);
      kodi.Frame(false, true, 1, true);
      Check(kodi.Shown(), where + "what is over the film alone is not drawn over what was there");
    }
  // a screenshot of what goes out with the menus' own output, an SDR video with nothing over it or a black screen: it is
  // read before the frame goes out, and its picture is made by then; without a screenshot, as it goes out
  for (const int which : {0, 1, 2, 3, 4})
  {
    Kodi kodi;
    kodi.Changes(WHOLE, 0);
    screen.m_dvMenus = which != 2;
    native = which != 3;
    screen.waits = which != 1;
    screen.m_dvFrame = which == 4;
    kodi.Frame();
    const char* const names[]{"a screenshot with nothing over the video has its picture",
                              "without one, it is made as the frame goes out",
                              "the picture of a film in Dolby Vision is not touched",
                              "nor another output",
                              "nor is it made twice"};
    Check(screen.m_guiFboClean && screen.prepared == (which == 0 ? 1 : 0), names[which]);
  }
  // the menus alone, at rest: one frame for a change, however old the buffers are, and none for anything else
  for (const int old : {0, 1, 2, 3, 4})
    for (const int eyes : {1, 2})
    {
      const std::string where = "the menus at rest, a buffer of age " + std::to_string(old) + (eyes == 2 ? ", in 3D: " : ": ");
      Kodi kodi;
      rests = true;
      native = false;
      age = old;
      bool once = true, right = true;
      for (int to = 5; to < 15; ++to)
      {
        kodi.Changes(to == 5 ? WHOLE : CRect(1, 1, 3, 2), to);
        for (int frame = 0; frame < 20; ++frame)
        {
          if (frame)
            kodi.Asks();
          kodi.Frame(false, false, eyes);
          once &= kodi.presented == (frame == 0) && (drawn == 0) == (frame != 0);
          right &= kodi.Shown() && Same();
        }
      }
      Check(once, where + "each change is drawn and sent once, and nothing for what has nothing on the screen");
      Check(right, where + "and all of it is on the television");
      bool moves = true;
      for (int to = 20; to < 40; ++to)
      {
        kodi.Changes({1, 1, 3, 2}, to);
        kodi.Frame(false, false, eyes);
        moves &= kodi.presented && kodi.Shown();
      }
      Check(moves, where + "what moves is drawn in each frame");
    }
  // advancedsettings.xml asks for the parts that changed: they are drawn into an FBO that is emptied
  for (const int way : {0, 1, 2, 5, 6})
  {
    Kodi kodi;
    const int eyes = 1 + way / 4;
    CServiceBroker::GetSettingsComponent()->advanced->m_guiAlgorithmDirtyRegions = way % 4;
    kodi.Changes(WHOLE, 5);
    kodi.Frame();
    bool rest = true;
    for (int to = 8; to < 16; ++to)
    {
      kodi.Changes({1, 1, 3, 2}, to);
      kodi.Frame(false, true, eyes);
      rest &= kodi.Shown();
    }
    Check(rest, "algorithmdirtyregions " + std::to_string(way % 4) + ", eyes " + std::to_string(eyes) +
                    ": a part that changes, and the rest stays");
    CServiceBroker::GetSettingsComponent()->advanced->m_guiAlgorithmDirtyRegions = 3;
  }
  // whatever comes, in any order
  std::mt19937 dice(31);
  for (int film = 0; film < 40; ++film)
  {
    Kodi kodi;
    int wrong = 0, alone = 0, next = 1;
    for (int frame = 0; frame < 500; ++frame)
    {
      const unsigned what = dice();
      if (what % 4)
        kodi.Moves(++next);
      const int x = static_cast<int>(dice() % 12), y = static_cast<int>(dice() % 6);
      const CRect where(static_cast<float>(x), static_cast<float>(y), static_cast<float>(x + 1 + static_cast<int>(dice() % 4)),
                        static_cast<float>(y + 1 + static_cast<int>(dice() % 3)));
      if ((what >> 4) % 11 == 0)
        kodi.Changes(where, (what >> 9) % 3 ? ++next : 0);
      if ((what >> 12) % 13 == 0)
        kodi.Marked(where, ++next);
      if ((what >> 16) % 50 == 0)
        kodi.Changes(WHOLE, 0);
      if (dice() % 3 == 0)
        kodi.Asks(where.x1, where.y1);
      age = static_cast<int>(dice() % 6);
      native = film % 2;
      rests = film % 4 > 1;
      if (dice() % 97 == 0)
      {
        screen.m_guiFboWidth = 0;
        fbo.fill(99);
      }
      reusable = (what >> 20) % 9 != 0;
      const bool leftOut = (what >> 24) % 5 == 0;
      const int much = kodi.Frame(leftOut);
      alone += much == ROOMS;
      wrong += !leftOut && (!Same() || !kodi.Shown() || !kodi.presented);
    }
    Check(wrong == 0 && alone > 50, "film " + std::to_string(film) + ": " + std::to_string(wrong) + " frames wrong, " +
                                        std::to_string(alone) + " of the room alone");
  }
  printf("GUI OVER THE VIDEO %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
  return failed ? 1 : 0;
}
