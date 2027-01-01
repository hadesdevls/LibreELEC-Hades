/*
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *  Copyright (C) 2026 LibreELEC Hades
 *
 *  What is drawn and sent while nothing changes in the interface (gui_rest.py puts the parts of the source here): the
 *  regions of the interface are the real ones (guilib/DirtyRegionTracker.*), the window's buffers and the display a model.
 *  A picture is eight places for each eye, each with the number of its last change.
 */

#include "guilib/DirtyRegionAging.h"
#include "guilib/DirtyRegionTracker.h"
#include "windowing/gbm/GuiRest.h"

#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#define HAVE_DVBRIDGE 1

using KODI::WINDOWING::GBM::CGuiRest;

static int checks = 0, failures = 0;
static void Check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

constexpr int PLACES = 8;
using Picture = std::array<std::array<int, PLACES>, 2>;

// --- the window system: the buffers, how old each is, and what goes out
struct Window
{
  int buffers{3};
  bool ages{true}; //!< the driver tells how old a buffer is; without it, always 2
  std::vector<Picture> queue;
  std::vector<int> sent; //!< the frame that each buffer went out in; 0: never
  int back{0}, frame{0};
  Picture screen{};
  CGuiRest rest;
  bool other{false}; //!< something else of the output waits, or a video has it
  int drawn{0};

  void Start(int count)
  {
    buffers = count;
    queue.assign(count, Picture{});
    for (auto& q : queue)
      q[0].fill(-1), q[1].fill(-1); // (never drawn)
    sent.assign(count, 0);
    screen[0].fill(-1), screen[1].fill(-1);
  }
  int GetBufferAge() const { return !ages ? 2 : sent[back] ? frame + 1 - sent[back] : 0; }
  bool GuiRests() const { return rest.Rests() && !other; }
};
static Window* g_window;

// --- the head of CGUIWindowManager::Render(), as it is in the source
struct Settings
{
  int m_guiAlgorithmDirtyRegions{DIRTYREGION_SOLVER_FILL_VIEWPORT_ON_CHANGE};
  bool m_guiSmartRedraw{false};
  bool m_guiVisualizeDirtyRegions{false};
};
static Settings g_settings;
static RenderStereoView g_view = RenderStereoView::OFF;
constexpr int MAX_BUFFER_AGE = 10;

struct Manager
{
  CDirtyRegionTracker m_tracker;
  bool m_presentedFrame{false}, m_changed{false};
  const std::function<Picture()> now;

  //! into the place of the eye that is drawn, or of both without 3D
  void Draw(Picture& buffer, int from, int to) const
  {
    for (int eye = 0; eye < 2; eye++)
      for (int n = from; n < to; n++)
        if (g_view == RenderStereoView::OFF || (g_view == RenderStereoView::RIGHT) == (eye == 1))
          buffer[eye][n] = now()[eye][n];
  }

  bool Render()
  {
#include "render.inc"
    const CDirtyRegionList regions = m_tracker.GetDirtyRegions(bufferAge + 1);
    auto& buffer = g_window->queue[g_window->back];
    bool rendered = false;
    const bool all = bufferAge == 0 || bufferAge > MAX_BUFFER_AGE ||
                     g_settings.m_guiAlgorithmDirtyRegions == DIRTYREGION_SOLVER_FILL_VIEWPORT_ALWAYS;
    if (all || (g_settings.m_guiAlgorithmDirtyRegions == DIRTYREGION_SOLVER_FILL_VIEWPORT_ON_CHANGE && !regions.empty()))
    {
      Draw(buffer, 0, PLACES);
      rendered = true;
    }
    else
      for (const auto& r : regions)
      {
        Draw(buffer, static_cast<int>(r.x1), static_cast<int>(r.x2));
        rendered = true;
      }
    m_presentedFrame |= rendered;
    return rendered;
  }
};

struct Play
{
  Window window;
  Picture picture{};
  int change{0};
  Manager manager{{}, false, false, [this] { return picture; }};
  bool stereo{false}, plain{true}, taken{true};

  explicit Play(int buffers)
  {
    g_window = &window;
    window.Start(buffers);
    manager.m_tracker.SelectAlgorithm();
    Change(0, PLACES);
  }
  void Change(int from, int to)
  {
    ++change;
    for (int n = from; n < to; n++)
      picture[0][n] = picture[1][n] = change;
    manager.m_tracker.MarkDirtyRegion(CDirtyRegion(static_cast<float>(from), 0, static_cast<float>(to), 1));
  }
  //! frames of the application; returns how many were drawn and sent
  int Frames(int count)
  {
    int sent = 0;
    for (; count; count--)
    {
      bool rendered = false;
      for (const auto view : stereo ? std::vector{RenderStereoView::LEFT, RenderStereoView::RIGHT}
                                    : std::vector{RenderStereoView::OFF})
      {
        g_view = view;
        rendered |= manager.Render();
      }
      if (!rendered)
        continue;
      ++sent;
      window.rest.Frame(plain, taken);
      if (taken)
      {
        window.screen = window.queue[window.back];
        window.sent[window.back] = ++window.frame;
        window.back = (window.back + 1) % window.buffers;
      }
    }
    return sent;
  }
  bool Shown() const { return window.screen == picture; }
};

static void Regions()
{
  for (const int algorithm : {DIRTYREGION_SOLVER_FILL_VIEWPORT_ON_CHANGE, DIRTYREGION_SOLVER_COST_REDUCTION})
    for (const bool ages : {true, false})
      for (int buffers = 1; buffers <= 5; buffers++)
        for (const bool stereo : {false, true})
        {
          if (!ages && (buffers > 3 || algorithm != DIRTYREGION_SOLVER_FILL_VIEWPORT_ON_CHANGE))
            continue; // (a driver that does not tell: as Kodi has it, two and one more)
          g_settings.m_guiAlgorithmDirtyRegions = algorithm;
          const std::string name = std::string(algorithm == DIRTYREGION_SOLVER_COST_REDUCTION ? "parts, " : "all, ") +
                                   std::to_string(buffers) + " buffers" + (ages ? "" : " of a fixed age") + (stereo ? ", 3D" : "");
          Play p(buffers);
          p.window.ages = ages;
          p.stereo = stereo;
          p.Frames(5);
          // the first changes come while it is not known yet that nothing else goes on: drawn as before
          for (int n = 0; n < 12; n++)
          {
            p.Change(n % PLACES, n % PLACES + 1);
            p.Frames(20);
          }
          Check(p.window.GuiRests(), name + ": frames of the interface alone, all taken: at rest");
          Check(p.Frames(600) == 0, name + ": ten seconds with nothing changing, nothing drawn");
          // the minute of the clock
          bool one = true, right = true;
          for (int n = 0; n < 40; n++)
          {
            p.Change(n * 3 % PLACES, n * 3 % PLACES + 1);
            one = one && p.Frames(60) == 1;
            right = right && p.Shown();
          }
          Check(one, name + ": each change, one frame");
          Check(right, name + ": ... and the display has all of the changes, in whichever buffer they were drawn");
          // things that move
          right = true;
          for (int n = 0; n < 60; n++)
          {
            p.Change(n * 5 % PLACES, n * 5 % PLACES + 1);
            right = right && p.Frames(1) == 1 && p.Shown();
          }
          Check(right, name + ": something that moves, a frame each time and the display with all of it");
          Check(p.Frames(60) == 0, name + ": ... and none once it stands still");
          // something else of the output: as many frames as before, until it is quiet again
          p.window.rest.Disturbed();
          p.Change(2, 4);
          Check(p.Frames(60) > (ages ? buffers : 1) && p.Shown(),
                name + ": after a change of the output, a change is drawn into every buffer, as before");
          p.window.rest.Disturbed();
          for (int n = 0; n < 12; n++)
          {
            p.Change(n % PLACES, n % PLACES + 1);
            p.Frames(20);
          }
          p.window.other = true;
          p.Change(5, 6);
          Check(p.Frames(60) > (ages ? buffers : 1) && p.Shown(), name + ": with a video on the output, as before");
          p.window.other = false;
          p.Change(6, 7);
          Check(p.Frames(60) == 1 && p.Shown(), name + ": ... and one again after it");
          // a frame that the driver refuses is not on the screen
          p.taken = false;
          p.Change(1, 3);
          p.Frames(1);
          p.taken = true;
          p.Frames(60);
          Check(p.Shown(), name + ": a frame that was refused is sent again");
        }
  // a region that is nowhere is no change
  g_settings.m_guiAlgorithmDirtyRegions = DIRTYREGION_SOLVER_FILL_VIEWPORT_ON_CHANGE;
  Play p(3);
  for (int n = 0; n < 12; n++)
  {
    p.Change(0, 1);
    p.Frames(20);
  }
  p.manager.m_tracker.MarkDirtyRegion(CDirtyRegion(3, 3, 3, 3));
  Check(p.Frames(20) == 0, "an empty region draws nothing");
  // the two ways of the advanced settings that draw always
  g_settings.m_guiAlgorithmDirtyRegions = DIRTYREGION_SOLVER_FILL_VIEWPORT_ALWAYS;
  Check(p.Frames(20) == 20, "\"always\" in advancedsettings.xml still draws every frame");
  g_settings.m_guiAlgorithmDirtyRegions = DIRTYREGION_SOLVER_FILL_VIEWPORT_ON_CHANGE;
  p.Frames(20);
  g_settings.m_guiVisualizeDirtyRegions = true;
  p.Frames(1);
  p.Change(0, 1);
  Check(p.Frames(20) > 5, "... and the regions shown on the screen are drawn as before");
  g_settings.m_guiVisualizeDirtyRegions = false;

  CGuiRest r;
  for (unsigned int n = 1; n < CGuiRest::FRAMES; n++)
    r.Frame(true, true);
  Check(!r.Rests(), "a few frames are not enough");
  r.Frame(true, true);
  Check(r.Rests(), "... and then they are");
  r.Frame(false, true);
  Check(!r.Rests(), "a frame that carried something else starts the count again");
  for (unsigned int n = 0; n < CGuiRest::FRAMES; n++)
    r.Frame(true, true);
  r.Frame(true, false);
  Check(!r.Rests(), "... as one that was not taken");
}

// --- the wait of a title that is longer than its place: guilib/GUIFont.*
static unsigned int g_now = 0;
struct CTimeUtils
{
  static unsigned int GetFrameTime() { return g_now; }
};
struct CServiceBroker
{
  static Window* GetWinSystem() { return g_window; }
  struct Component
  {
    Settings* GetAdvancedSettings() { return &g_settings; }
  };
  static Component* GetSettingsComponent()
  {
    static Component component;
    return &component;
  }
};
using CWinSystemBase = Window;
using character_t = uint64_t;
using vecText = std::vector<character_t>;
#include "scroll.inc"

struct CGUIFont
{
  float GetTextWidth(std::span<const character_t> text) { return 10.0f * static_cast<float>(text.size()); }
  bool UpdateScrollInfo(std::span<const character_t> text, CScrollInfo& scrollInfo);
};
#include "update.inc"

static void Titles()
{
  Window window;
  g_window = &window;
  CGUIFont font;
  const vecText text(40, 'a');
  for (const unsigned int rate : {24U, 60U, 120U})
    for (const unsigned int start : {0U, 1U, 5000U, 0xffffff00U})
      for (const bool smart : {false, true})
      {
        g_settings.m_guiSmartRedraw = smart;
        const std::string name = std::to_string(rate) + " Hz from " + std::to_string(start) + (smart ? ", smart redraw" : "");
        CScrollInfo info;
        const float at = info.m_pixelPos;
        for (int round = 0; round < 2; round++, info.Reset())
        {
          unsigned int asked = 0, waited = 0, n = 0;
          for (; n < 10 * rate && info.m_pixelPos == at; n++)
          {
            g_now = start + round * 20000 + n * 1000 / rate;
            const bool draw = font.UpdateScrollInfo(text, info);
            waited = n * 1000 / rate;
            if (info.m_pixelPos == at)
              asked += draw;
            else
              Check(draw, name + ": drawn once it moves");
          }
          Check(waited >= 830 && waited <= 830 + 2 * 1000 / rate, name + ": it waits as long as at 60 Hz before (" +
                                                                      std::to_string(waited) + " ms)");
          Check(smart ? asked + 1 == n : asked == 0, name + ": " + (smart ? "looked at in every frame" : "nothing is drawn while it waits"));
          bool moves = true;
          for (int k = 0; k < 10; k++, n++)
          {
            g_now = start + round * 20000 + n * 1000 / rate;
            moves = moves && font.UpdateScrollInfo(text, info);
          }
          Check(moves, name + ": ... and it goes on moving, with no other wait");
        }
      }
  g_settings.m_guiSmartRedraw = false;
  CScrollInfo none(0);
  Check(font.UpdateScrollInfo(text, none), "a title without a wait moves at once");
}

// --- the window's buffer, cleared where the interface goes over a picture: WinSystemGbmGLESContext.*
static int g_clears = 0;
constexpr int GL_COLOR_BUFFER_BIT = 1;
static void glClearColor(float, float, float, float) {}
static void glClear(int) { ++g_clears; }
struct CWholeBuffer
{
  CWholeBuffer(int, int) {}
};
namespace KODI::RENDERING::GLES
{
static float GuiCompositeClearBlack(int, bool) { return 0; }
} // namespace KODI::RENDERING::GLES

struct Output
{
  struct Planes
  {
    void* GetVideoPlane() { return nullptr; }
    void* GetGuiPlane() { return nullptr; }
  }* m_DRM{nullptr};
  struct
  {
    void EndRender() {}
  } m_guiFbo;
  struct
  {
    bool HoldsOutput() const { return false; }
  } m_outputHandover;
  struct
  {
    void FoundNothing(bool) {}
  } m_dvGuiReuse;
  bool m_guiFboDrawing{false}, m_guiPassFoundNothing{false}, m_guiWillRender{false}, m_guiPassDrew{false}, m_guiReusing{false},
      m_guiBackDrawn{false}, m_backClearWaits{false}, m_dvGuiRetry{false}, m_guiVideoLast{false}, m_guiVideoNow{false};
  int m_guiPassElements{0}, m_compositeCodeBits{0}, m_nWidth{3840}, m_nHeight{2160};
  int GetGUIElementCount() const { return 1; }
  void ClearBack();
  void EndGuiComposite();
  void CompositeGui();
#include "note.inc"

  //! one frame: the pass of the interface (skipped, or it drew or not), the picture; whether it goes to the screen, and
  //! whether the picture was drawn over a buffer that had been cleared in it
  struct Out
  {
    bool shown, clean;
  };
  Out Frame(bool pass, bool drew, bool picture, int eyes = 1)
  {
    const int before = g_clears;
#include "begin.inc"
    m_guiWillRender = pass;
    m_guiReusing = !pass;
    m_guiPassDrew = pass && drew;
    EndGuiComposite();
    for (int eye = 0; picture && eye < eyes; eye++)
      NoteVideoDrawnInRenderEx();
    const bool clean = g_clears == before + 1;
    CompositeGui();
    return {drew || m_guiBackDrawn, clean};
  }
};
#include "output.inc"

static void Clears()
{
  Output o;
  o.Frame(true, true, false);
  Check(g_clears == 1, "a frame of the interface: its buffer is cleared once");
  g_clears = 0;
  bool none = true;
  for (int n = 0; n < 3600; n++)
    none = none && !o.Frame(true, false, false).shown;
  Check(none && g_clears == 0, "a minute at rest with the interface composited: nothing shown and nothing cleared, " +
                                   std::to_string(g_clears) + " times");
  auto f = o.Frame(true, true, false);
  Check(f.shown && f.clean, "... and the next change is drawn over a cleared buffer");
  // a video under it, whatever the pass of the interface does
  for (const bool pass : {true, false})
    for (const bool drew : {false, true})
      if (pass || !drew)
        for (int eyes = 1; eyes <= 2; eyes++)
        {
          g_clears = 0;
          f = o.Frame(pass, drew, true, eyes);
          Check(f.shown && f.clean && g_clears == 1,
                std::string("a picture, and the interface ") + (!pass ? "left out" : drew ? "drawn" : "with nothing new") +
                    (eyes == 2 ? ", in 3D" : "") + ": the bars around it are cleared, once");
        }
  // the picture ends, and nothing waits for the next one
  o.Frame(true, false, false);
  g_clears = 0;
  f = o.Frame(true, true, false);
  Check(g_clears == 1 && f.clean, "after a video, the interface over a cleared buffer, once");
}

int main()
{
  Regions();
  Titles();
  Clears();
  std::printf("Rest failures: %d/%d\n", failures, checks);
  return failures ? 1 : 0;
}
