// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
/*
 * LibreELEC Hades, TEST ONLY (host): the decisions of Dolby Vision for the menus (windowing/gbm/DVMenus.h) and of
 * the move of native output into another mode with them (windowing/gbm/DVModeMove.h), from the tree.
 *
 *  1. CDVMenus::Start(): every reason, in its order; Stays(); AfterVideo(); the wait after failures; what the log
 *     is told; an SDR video that goes out with them (videoscreen.hadesdvsdrvideo): SdrPicture() and CarriesSdr()
 *     field by field (also where the video goes out in another signal than the one that they hold the output in),
 *     and the setting for it turned off during the video; the user did not keep them in the signal (NOT_KEPT).
 *  2. CDVModeMove::Moves() without the menus is what it was (every combination of the fields it had), and with them
 *     moves into a mode of the menus, into the mode of a native video and into that of an SDR video that they carry,
 *     never into the mode of another video; nothing moves, and nothing is handed over, into another signal.
 *  3. A model of the window system (SetFullScreen(), SetVideoOutput(), the renderer's UnInit(), EndDVBridge(), the
 *     frames of the menus), as the tree has it with the menus, counting the changes of the TV's picture mode (into
 *     and out of Dolby Vision, into and out of HDR, and from one Dolby Vision signal to another) and of the HDMI
 *     mode, for videos played from the menus, and the signal that each video went out in; the same videos without
 *     the setting (as 1.0 RC4) for comparison; SDR videos with the setting for them, also where their renderer does
 *     not take them (the menus end after the move, in the mode of the video); the same in Low-Latency and with the
 *     HDMI 1.4b signalling; a video whose signal is not the one that the menus went out in.
 *  4. CDVMenus::LowLatencyWhite(): the GUI's white in Low-Latency within the display's peak.
 *  5. CDVMenusKeep (windowing/gbm/DVMenusKeep.h): the question for a signal that the menus were not kept in yet, and
 *     the bits of videoscreen.hadesdvmenuskept after each answer.
 *  6. An SDR video that goes out in Dolby Vision by itself, with the menus in SDR and at any refresh rate
 *     (windowing/gbm/DVSdrAlone.h, CDVMenus::Wanted()): when it is tried, how long the transport stays after it, what an
 *     answer that is not yes takes back, what is told where the mode does not carry it, and in the model the changes of
 *     the display for it and for the videos of a list.
 */
#include "windowing/gbm/DVMenus.h"
#include "windowing/gbm/DVMenusKeep.h"
#include "windowing/gbm/DVModeMove.h"
#include "windowing/gbm/DVSdrAlone.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using KODI::WINDOWING::GBM::CDVMenus;
using KODI::WINDOWING::GBM::CDVMenusKeep;
using KODI::WINDOWING::GBM::CDVModeMove;
using KODI::WINDOWING::GBM::CDVSdrAlone;
using Why = CDVMenus::Why;

static int g_failures = 0, g_checks = 0;
static void Check(bool ok, const std::string& what)
{
  g_checks++;
  if (!ok)
  {
    g_failures++;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

static CDVMenus::State Good()
{
  CDVMenus::State s;
  s.setting = true;
  s.signal = true;
  s.window = true;
  s.possible = true;
  return s;
}

static void Decisions()
{
  Check(CDVMenus::Start(Good(), false) == Why::NONE, "everything right: they start");
  struct Case
  {
    const char* name;
    void (*spoil)(CDVMenus::State&);
    Why why;
  };
  const Case cases[] = {
      {"setting off", [](CDVMenus::State& s) { s.setting = false; }, Why::SETTING},
      {"native off", [](CDVMenus::State& s) { s.nativeOff = true; }, Why::NATIVE_OFF},
      {"disabled", [](CDVMenus::State& s) { s.disabled = true; }, Why::DISABLED},
      {"video", [](CDVMenus::State& s) { s.video = true; }, Why::VIDEO},
      {"asleep", [](CDVMenus::State& s) { s.asleep = true; }, Why::ASLEEP},
      {"not looked", [](CDVMenus::State& s) { s.looked = false; }, Why::LOOK},
      {"busy", [](CDVMenus::State& s) { s.busy = true; }, Why::BUSY},
      {"regions", [](CDVMenus::State& s) { s.regions = true; }, Why::REGIONS},
      {"stereo", [](CDVMenus::State& s) { s.stereo = true; }, Why::STEREO},
      {"window", [](CDVMenus::State& s) { s.window = false; }, Why::WINDOW},
      {"signal", [](CDVMenus::State& s) { s.signal = false; }, Why::SIGNAL},
      {"not kept", [](CDVMenus::State& s) { s.refused = true; }, Why::NOT_KEPT},
      {"display", [](CDVMenus::State& s) { s.possible = false; }, Why::DISPLAY},
  };
  for (const auto& c : cases)
  {
    auto s = Good();
    c.spoil(s);
    Check(CDVMenus::Start(s, false) == c.why, std::string("Start(): ") + c.name);
    Check(*CDVMenus::Text(c.why) != 0, std::string("a text for ") + c.name);
  }
  Check(CDVMenus::Start(Good(), true) == Why::FAILED, "waiting after a failure: not started");
  // the order: the first reason wins (the setting before all, a video before what it leaves)
  {
    auto s = Good();
    s.setting = false;
    s.video = true;
    s.possible = false;
    Check(CDVMenus::Start(s, true) == Why::SETTING, "the setting is told before anything else");
    s.setting = true;
    Check(CDVMenus::Start(s, true) == Why::VIDEO, "a video before what the display says");
    s.video = false;
    s.busy = true;
    Check(CDVMenus::Start(s, true) == Why::BUSY, "what a video leaves before the display");
    // (a signal whose target cannot be used is told before an answer for it, which is never asked there; an
    // answer that was not yes before what the display says)
    s = Good();
    s.signal = false;
    s.refused = true;
    Check(CDVMenus::Start(s, false) == Why::SIGNAL, "a target that cannot be used before a signal not kept");
    s.signal = true;
    s.possible = false;
    Check(CDVMenus::Start(s, true) == Why::NOT_KEPT, "a signal not kept before the display and the wait");
  }
  // what ends them
  Check(CDVMenus::Stays(Good(), false, false) == Why::NONE, "they stay");
  Check(CDVMenus::Stays(Good(), true, false) == Why::LOOK, "a hot-plug event ends them");
  Check(CDVMenus::Stays(Good(), false, true) == Why::VIDEO, "a game ends them");
  {
    auto s = Good();
    s.asleep = true;
    Check(CDVMenus::Stays(s, false, false) == Why::ASLEEP, "the display put to sleep ends them");
    s = Good();
    s.setting = false;
    Check(CDVMenus::Stays(s, false, false) == Why::SETTING, "the setting turned off ends them");
    s = Good();
    s.nativeOff = true;
    Check(CDVMenus::Stays(s, false, false) == Why::NATIVE_OFF, "native output turned off ends them");
    s = Good();
    s.stereo = true;
    Check(CDVMenus::Stays(s, false, false) == Why::STEREO, "a stereoscopic GUI ends them");
    // the answer for the signal that they go out in was not yes (CDVMenusKeep): they end at once
    s = Good();
    s.refused = true;
    Check(CDVMenus::Stays(s, false, false) == Why::NOT_KEPT, "not kept in the signal that they go out in ends them");
    s.sdrVideo = true;
    Check(CDVMenus::Stays(s, false, false) == Why::NOT_KEPT, "... also with an SDR video, whose setting is on");
    s.nativeOff = true;
    Check(CDVMenus::Stays(s, false, false) == Why::NATIVE_OFF, "... native output turned off is told first");
    // a video plays, or what it leaves: their own transitions, not Stays()
    s = Good();
    s.video = true;
    s.busy = true;
    s.possible = false;
    s.signal = false;
    Check(CDVMenus::Stays(s, false, false) == Why::NONE, "a video's transitions are not Stays()'s");
  }
  // an SDR video that goes out with them (videoscreen.hadesdvsdrvideo)
  {
    auto s = Good();
    s.sdrVideo = true;
    s.sdrSetting = true;
    Check(CDVMenus::Stays(s, false, false) == Why::NONE, "an SDR video goes out with them while its setting is on");
    s.sdrSetting = false;
    Check(CDVMenus::Stays(s, false, false) == Why::SDR_OFF, "... and that setting turned off ends them");
    Check(*CDVMenus::Text(Why::SDR_OFF) != 0, "a text for the setting for SDR videos turned off");
    s.sdrVideo = false;
    Check(CDVMenus::Stays(s, false, false) == Why::NONE, "that setting off ends nothing while no SDR video goes out");
    s = Good();
    s.sdrVideo = true;
    s.setting = false;
    // (3.1: Wanted() is false with an SDR video only where both settings are off, and the menus' may never have been on)
    Check(CDVMenus::Stays(s, false, false) == Why::SDR_OFF, "neither setting on during an SDR video: told of the SDR videos");
    s.setting = true;
    s.nativeOff = true;
    Check(CDVMenus::Stays(s, false, false) == Why::NATIVE_OFF, "... and native output turned off");
  }
  {
    CDVMenus::Sdr v;
    v.open = v.signal = v.sdr = v.primaries = v.mono = v.drawn = v.surface = true;
    Check(CDVMenus::SdrPicture(v) && CDVMenus::CarriesSdr(v), "an SDR picture that they carry");
    const struct
    {
      const char* name;
      bool CDVMenus::Sdr::*field;
      bool picture; //!< the field is asked of the picture (SdrPicture()), else of its renderer and output only
    } fields[] = {{"not open", &CDVMenus::Sdr::open, true},          {"not SDR", &CDVMenus::Sdr::sdr, true},
                  {"BT.2020 primaries", &CDVMenus::Sdr::primaries, true}, {"3D", &CDVMenus::Sdr::mono, true},
                  {"not drawn by its renderer", &CDVMenus::Sdr::drawn, false},
                  {"another surface", &CDVMenus::Sdr::surface, false},
                  {"the video in another signal than the menus", &CDVMenus::Sdr::signal, true}};
    for (const auto& f : fields)
    {
      auto w = v;
      w.*f.field = false;
      Check(CDVMenus::SdrPicture(w) == !f.picture, std::string("SdrPicture(): ") + f.name);
      Check(!CDVMenus::CarriesSdr(w), std::string("CarriesSdr() refuses: ") + f.name);
    }
  }
  // after a native video
  CDVMenus::After a;
  a.setting = a.signal = a.live = a.window = a.modeAfter = true;
  Check(CDVMenus::AfterVideo(a, false), "a native video hands the output back to the menus");
  Check(!CDVMenus::AfterVideo(a, true), "... not while they wait after a failure");
  const struct
  {
    const char* name;
    bool CDVMenus::After::*field;
    bool bad;
  } after[] = {{"setting", &CDVMenus::After::setting, false},     {"native off", &CDVMenus::After::nativeOff, true},
               {"signal", &CDVMenus::After::signal, false},       {"not kept", &CDVMenus::After::refused, true},
               {"live", &CDVMenus::After::live, false},           {"window", &CDVMenus::After::window, false},
               {"mode after", &CDVMenus::After::modeAfter, false}, {"asleep", &CDVMenus::After::asleep, true},
               {"regions", &CDVMenus::After::regions, true},      {"hotplug", &CDVMenus::After::hotplug, true}};
  for (const auto& f : after)
  {
    auto b = a;
    b.*f.field = f.bad;
    Check(!CDVMenus::AfterVideo(b, false), std::string("AfterVideo() refuses: ") + f.name);
  }
  // the wait after failures
  CDVMenus p;
  Check(!p.Waiting(0), "no failure: no wait");
  p.Failed(1000);
  Check(p.Waiting(1000 + CDVMenus::FIRST_WAIT_MS - 1) && !p.Waiting(1000 + CDVMenus::FIRST_WAIT_MS),
        "after the first failure, 30 s");
  p.Failed(100000);
  Check(p.Waiting(100000 + CDVMenus::SECOND_WAIT_MS - 1) && !p.Waiting(100000 + CDVMenus::SECOND_WAIT_MS),
        "after the second, 5 minutes");
  p.Failed(900000);
  Check(p.Waiting(900000 + 100LL * 3600 * 1000), "after the third, until forgiven");
  p.Forgive();
  Check(!p.Waiting(900001) && p.Failures() == 0, "forgiven: tried again");
  // the log: a reason once, until it changes or is asked again
  Check(p.Tell(Why::DISPLAY) && !p.Tell(Why::DISPLAY) && p.Tell(Why::WINDOW) && p.Tell(Why::DISPLAY),
        "a reason is told when it changes");
  p.TellAgain();
  Check(p.Tell(Why::DISPLAY), "... and again after TellAgain()");
}

// the formula of CDVModeMove::Moves() before the menus (1.0 RC4)
static bool OldMoves(const CDVModeMove::State& s)
{
  return s.captured && s.transportLive && !s.disabled && s.joins && s.transportMode && !s.linkFromScratch &&
         ((s.rendererNative && !s.endWaits) || (s.endWaits && s.nativeOpens));
}

static void Moves()
{
  unsigned same = 0, all = 0, never = 0, other = 0;
  for (unsigned m = 0; m < (1u << 12); m++)
  {
    CDVModeMove::State s;
    s.captured = m & 1;
    s.transportLive = m & 2;
    s.disabled = m & 4;
    s.joins = m & 8;
    s.transportMode = m & 16;
    s.rendererNative = m & 32;
    s.endWaits = m & 64;
    s.nativeOpens = m & 128;
    s.linkFromScratch = m & 256;
    s.videoOpens = m & 512;
    s.sdrOpens = m & 1024;
    s.menus = m & 2048;
    if (!s.menus)
    {
      all++;
      // (an SDR video that goes out in Dolby Vision by itself takes the transport of a native one that ended as
      // another native one does; without it, exactly what it was)
      auto old = s;
      old.nativeOpens = s.nativeOpens || (s.sdrOpens && s.endWaits);
      same += CDVModeMove::Moves(s) == OldMoves(old);
    }
    // Hades: the output held in another signal than the one that the next video goes out in: never moved
    s.otherSignal = true;
    other++;
    never += !CDVModeMove::Moves(s);
  }
  Check(same == all, "without the menus, Moves() is what it was in all " + std::to_string(all) + " cases");
  Check(never == other, "into another signal, nothing moves (" + std::to_string(never) + " of " +
                            std::to_string(other) + " cases)");
  CDVModeMove::State s;
  s.captured = s.transportLive = s.joins = s.transportMode = true;
  s.menus = true;
  Check(CDVModeMove::Moves(s), "the menus move into another mode of the menus");
  s.menusStay = false;
  Check(!CDVModeMove::Moves(s), "... not where they are there for an SDR video alone, which is over");
  s.videoOpens = s.sdrOpens = true;
  Check(CDVModeMove::Moves(s), "... but into the mode of the next SDR video of a list");
  s.sdrOpens = false;
  s.nativeOpens = true;
  Check(CDVModeMove::Moves(s), "... and into that of a native one");
  s.videoOpens = s.nativeOpens = false;
  s.menusStay = true;
  s.videoOpens = true;
  Check(!CDVModeMove::Moves(s), "... not into the mode of a video that does not go out natively");
  s.sdrOpens = true;
  Check(CDVModeMove::Moves(s), "... into the mode of an SDR video that they carry");
  {
    auto t = s;
    t.endWaits = true;
    Check(!CDVModeMove::Moves(t), "... not while the end of a native video waits for a change of mode");
    for (int f = 0; f < 6; f++)
    {
      t = s;
      const char* what = f == 0 ? "disabled" : f == 1 ? "not live" : f == 2 ? "not joined" : f == 3 ? "no transport mode" : f == 4 ? "link from scratch" : "another signal";
      if (f == 0) t.disabled = true;
      if (f == 1) t.transportLive = false;
      if (f == 2) t.joins = false;
      if (f == 3) t.transportMode = false;
      if (f == 4) t.linkFromScratch = true;
      if (f == 5) t.otherSignal = true;
      Check(!CDVModeMove::Moves(t), std::string("the menus with an SDR video do not move: ") + what);
    }
  }
  s.sdrOpens = false;
  s.nativeOpens = true;
  Check(CDVModeMove::Moves(s), "... into the mode of a native video that opens");
  for (int f = 0; f < 6; f++)
  {
    auto t = s;
    const char* what = f == 0 ? "disabled" : f == 1 ? "not live" : f == 2 ? "not joined" : f == 3 ? "no transport mode" : f == 4 ? "link from scratch" : "another signal";
    if (f == 0) t.disabled = true;
    if (f == 1) t.transportLive = false;
    if (f == 2) t.joins = false;
    if (f == 3) t.transportMode = false;
    if (f == 4) t.linkFromScratch = true;
    if (f == 5) t.otherSignal = true;
    Check(!CDVModeMove::Moves(t), std::string("the menus do not move: ") + what);
  }
  Check(CDVModeMove::HandsOver(true, true, true, true, true, false),
        "a native video in the same surface and signal takes them over");
  Check(!CDVModeMove::HandsOver(true, true, false, true, true, false) &&
            !CDVModeMove::HandsOver(true, true, true, false, true, false),
        "... not one that does not draw natively, nor one in another surface");
  Check(!CDVModeMove::HandsOver(true, true, true, true, true, true),
        "... nor one that goes out in another signal (Low-Latency, Standard, the HDMI 1.4b signalling)");
}

// --- the model: the screen and the TV's picture mode, the window system as the tree has it
enum class Signal
{
  SDR,
  HDR10,
  DV, //!< Dolby Vision Standard
  DV_LL, //!< Dolby Vision Low-Latency
  DV_14B, //!< Dolby Vision with the HDMI 1.4b signalling
};
//! the Dolby Vision signal that native output goes out in (NativeDVSignal(): the display and the settings, read
//! again as a video starts)
enum class Dv
{
  STANDARD,
  LOW_LATENCY,
  HDMI14B,
};
static Signal Out(Dv d)
{
  return d == Dv::LOW_LATENCY ? Signal::DV_LL : d == Dv::HDMI14B ? Signal::DV_14B : Signal::DV;
}
static const char* Name(Signal s)
{
  return s == Signal::SDR     ? "SDR"
         : s == Signal::HDR10 ? "HDR10"
         : s == Signal::DV    ? "DV"
         : s == Signal::DV_LL ? "DV LL"
                              : "DV 1.4b";
}
struct Model
{
  bool menusSetting = false;
  //! SDR videos in Dolby Vision too (videoscreen.hadesdvsdrvideo), and whether the renderer of one takes it (draws it
  //! under the GUI, in the surface of the transport)
  bool sdrSetting = false, sdrTaken = true;
  bool carrying = false; //!< an SDR video goes out with the menus
  bool over = false; //!< ... by itself (CDVSdrAlone), and it is over
  bool carried = false; //!< ... did, in this model
  //! the signal that a video would go out in now (NativeDVSignal()), and the one that native output holds the
  //! output in (the menus go out in the first, and a video takes the output from them only in the same one:
  //! HeldSignalIsNow())
  Dv now = Dv::STANDARD, heldDv = Dv::STANDARD;
  // the screen
  std::string mode = "M60";
  Signal signal = Signal::SDR;
  Signal during = Signal::SDR; //!< the signal of the video's frames
  int hdmiChanges = 0, pictureChanges = 0;
  // Kodi
  std::string selected = "M60", gui = "M60";
  bool needModeset = false, captured = false, live = false, menus = false, rendererNative = false;
  bool movePending = false, deferred = false;
  bool held = false; //!< a change of mode for a video that opens waits for its output (CModeChangeHold, START)
  Signal pending = Signal::SDR; //!< the signalling of the ordinary output, as Kodi asks for it

  void Commit(Signal to)
  {
    const bool modeChanges = needModeset && selected != mode;
    if (modeChanges || to != signal)
      hdmiChanges++;
    if (to != signal)
      pictureChanges++;
    if (needModeset)
      mode = selected;
    needModeset = false;
    signal = to;
  }
  void EndDVBridge(bool withMode)
  {
    menus = false;
    deferred = false;
    over = false;
    if (!captured)
      return;
    if (!withMode && !movePending)
      needModeset = false; // (nvidia: off and on in the mode on the screen: one change of the link)
    Commit(pending);
    captured = live = movePending = false;
  }
  //! a frame of the GUI (PresentRender())
  void GuiFrame()
  {
    if (menus && over && mode == gui && selected == gui && !needModeset)
    {
      EndDVBridge(false); // (no change of mode came: CDVSdrAlone::Waits() ends)
      return;
    }
    if (menus)
    {
      Commit(Out(heldDv));
      live = true;
      movePending = false;
      return;
    }
    if (captured)
      return;
    // DVMenusUpdate(): no video, nothing left of one (a hold is BUSY); in the signal that a video would go out in now
    if (menusSetting && !held && !rendererNative && signal == Signal::SDR && pending == Signal::SDR && mode == gui)
    {
      captured = true;
      menus = true;
      heldDv = now;
      Commit(Out(heldDv));
      live = true;
      return;
    }
    // (while a change of mode waits for a video, the GUI goes out alone in the mode on the screen)
    if (!held && (needModeset || pending != signal))
      Commit(pending);
  }
  //! SetFullScreen(res): told by VideoPlayer for a video that opens (videoOpens, nativeOpens; sdr: an SDR video)
  void SetFullScreen(const std::string& res, bool videoOpens, bool nativeOpens, bool sdr)
  {
    if (res == selected)
      return;
    CDVModeMove::State s;
    s.captured = captured;
    s.transportLive = live;
    s.joins = captured;
    s.transportMode = true;
    s.rendererNative = rendererNative;
    s.endWaits = deferred;
    s.nativeOpens = nativeOpens;
    s.menus = menus;
    s.menusStay = menusSetting || carrying;
    s.videoOpens = videoOpens;
    // (DVModeMoves(): the signal held is not the one of now; an SDR video that the menus carry, in their signal)
    s.otherSignal = captured && heldDv != now;
    s.sdrOpens = (menus || deferred) && videoOpens && !nativeOpens && sdr && sdrSetting && heldDv == now;
    if (CDVModeMove::Moves(s))
    {
      selected = res;
      needModeset = true;
      movePending = true;
      if (deferred)
        deferred = false;
      return;
    }
    if ((deferred || movePending || menus) && captured)
    {
      selected = res;
      needModeset = true;
      EndDVBridge(true);
      held = videoOpens; // (HoldsModeForVideo() then holds it, with the mode on the screen already)
      return;
    }
    EndDVBridge(false);
    selected = res;
    needModeset = true;
    // a video's change of mode waits for its output (CModeChangeHold, START); the GUI's goes out alone
    held = videoOpens;
    if (!videoOpens)
      Commit(pending);
  }
  //! the renderer of a video is configured (SetVideoOutput(&picture), and its output)
  void Configure(bool native, Signal hdr)
  {
    rendererNative = native;
    held = false;
    // the hand-over (SetVideoOutput(): the menus' and that of an end that waits), only in the signal held
    if (native && captured && (menus || deferred) &&
        CDVModeMove::HandsOver(captured, true, native, true, menus || deferred, heldDv != now))
    {
      menus = false; // DVMenusHandToVideo() / the hand-over of CDVModeMove
      deferred = false;
      during = Out(heldDv);
      return;
    }
    // an SDR video by itself (DVSdrBegins()): it takes the transport of the native one that ended, or starts its own
    // with the change of mode that waits
    if (!native && hdr == Signal::SDR && sdrSetting && sdrTaken && !menus && mode.size() &&
        (captured ? (deferred || movePending) && heldDv == now : pending == Signal::SDR && signal == Signal::SDR))
    {
      menus = true;
      deferred = false;
      if (!captured)
      {
        captured = true;
        heldDv = now;
      }
      Commit(Out(heldDv));
      live = true;
      movePending = false;
    }
    // an SDR video that the menus carry (SetVideoOutput(): CDVMenus::CarriesSdr()): nothing changes
    CDVMenus::Sdr v;
    v.open = menus && sdrSetting;
    v.signal = heldDv == now;
    v.sdr = hdr == Signal::SDR && !native;
    v.primaries = v.mono = true;
    v.drawn = !native;
    v.surface = sdrTaken;
    if (CDVMenus::CarriesSdr(v))
    {
      carrying = carried = true;
      over = false;
      during = Out(heldDv);
      return;
    }
    if (captured)
      EndDVBridge(false);
    if (native)
    {
      captured = true;
      heldDv = now;
      Commit(Out(heldDv)); // the first frame carries the transport (and a held mode)
      live = true;
      during = signal;
      return;
    }
    pending = hdr;
    Commit(pending); // the HDR signalling with the mode that waited for it (START)
    during = signal;
  }
  //! the renderer goes (UnInit(): EndDVBridgeAfterVideo(), SetHDR(nullptr), SetVideoOutput(nullptr))
  void UnInit()
  {
    if (captured && rendererNative)
    {
      // DVMenusAfterVideo(): the menus go on in the video's signal, where it is the one of now
      CDVMenus::After a;
      a.setting = menusSetting;
      a.signal = heldDv == now;
      a.live = a.window = a.modeAfter = true;
      if (CDVMenus::AfterVideo(a, false))
        menus = true;
      else if (gui != mode || selected != gui)
        deferred = true; // EndDVBridgeAfterVideo(): waits for the change of mode
      else
        EndDVBridge(false);
    }
    rendererNative = false;
    over = carrying && !menusSetting; // (... or wait: CDVSdrAlone::Over())
    carrying = false; // (SetVideoOutput(nullptr): the menus go on alone)
    pending = Signal::SDR; // (an HDR video's end waits for the change of mode that follows: STOP)
  }
  void PlayVideo(const std::string& rate, bool native, Signal hdr, bool last = true)
  {
    SetFullScreen(rate, true, native, hdr == Signal::SDR && !native);
    GuiFrame(); // the GUI while the video opens
    Configure(native, hdr);
    // (DVSdrLook(): it went out in SDR, as another output had to leave first, and it can go out in Dolby Vision now)
    if (!carrying && !native && hdr == Signal::SDR && sdrSetting && !captured && signal == Signal::SDR)
      Configure(native, hdr);
    if (carrying)
      GuiFrame(); // a frame of the video with the menus
    UnInit();
    if (!last)
      return; // (another video of a list opens)
    SetFullScreen(gui, false, false, false);
    GuiFrame();
    GuiFrame();
  }
};

//! one video played from the menus: menusDv, the signal that the menus went out in; videoDv, the one that the
//! video goes out in (the display or the settings changed in between)
static void Counts(bool setting, const char* what, const std::string& rate, bool native, Signal hdr, int hdmi,
                   int picture, bool sdrSetting = false, bool sdrTaken = true, bool carried = false,
                   Dv menusDv = Dv::STANDARD, Dv videoDv = Dv::STANDARD)
{
  Model m;
  m.menusSetting = setting;
  m.sdrSetting = sdrSetting;
  m.sdrTaken = sdrTaken;
  m.now = menusDv;
  m.GuiFrame(); // the menus start (with the setting)
  m.now = videoDv; // (the settings of the signal, read again as the video starts)
  const int h0 = m.hdmiChanges, p0 = m.pictureChanges;
  m.PlayVideo(rate, native, hdr);
  const int h = m.hdmiChanges - h0, p = m.pictureChanges - p0;
  // the menus come back in the signal of now; the video went out natively, carried, or as without native output
  const Signal end = setting ? Out(videoDv) : Signal::SDR;
  const Signal during = native || carried ? Out(videoDv) : hdr;
  char line[320];
  std::snprintf(line, sizeof(line), "%-40s %s: %d HDMI change(s), %d of the picture mode (expected %d, %d), video in %s%s%s%s",
                what, !setting ? "SDR menus   " : sdrSetting ? "DV, SDR too " : "menus in DV ", h, p, hdmi, picture,
                Name(m.during), m.signal == end && m.mode == "M60" ? "" : " - NOT BACK",
                m.carried == carried ? "" : carried ? " - NOT CARRIED" : " - CARRIED",
                m.during == during ? "" : " - NOT ITS SIGNAL");
  std::printf("%s\n", line);
  Check(h == hdmi && p == picture && m.signal == end && m.mode == "M60" && m.carried == carried && m.during == during,
        line);
}

//! an SDR video in Dolby Vision by itself: the menus in SDR in the mode gui, and the videos one after another
//! ("S24": SDR at 24 Hz; "D60": native Dolby Vision at 60 Hz; "H24": HDR10 at 24 Hz)
static void Alone(const char* gui, const std::vector<std::string>& videos, int hdmi, int picture, bool taken = true)
{
  Model m;
  m.sdrSetting = true;
  m.sdrTaken = taken;
  m.gui = m.mode = m.selected = gui;
  m.GuiFrame();
  std::string what = gui, out;
  for (size_t n = 0; n < videos.size(); n++)
  {
    const auto& v = videos[n];
    m.PlayVideo("M" + v.substr(1), v[0] == 'D', v[0] == 'H' ? Signal::HDR10 : v[0] == 'D' ? Signal::DV : Signal::SDR,
                n + 1 == videos.size());
    what += " " + v;
    out += std::string(n ? ", " : "") + Name(m.during);
    const Signal wanted = v[0] == 'H' ? Signal::HDR10 : v[0] == 'S' && !taken ? Signal::SDR : Signal::DV;
    Check(m.during == wanted, "SDR menus at " + what + ": the last video goes out in " + Name(m.during));
  }
  char line[320];
  std::snprintf(line, sizeof(line), "SDR menus at %-24s: %d HDMI change(s), %d of the picture mode (expected %d, %d), videos in %s%s",
                what.c_str(), m.hdmiChanges, m.pictureChanges, hdmi, picture, out.c_str(),
                m.signal == Signal::SDR && m.mode == gui && !m.captured ? "" : " - NOT BACK");
  std::printf("%s\n", line);
  Check(m.hdmiChanges == hdmi && m.pictureChanges == picture && m.signal == Signal::SDR && m.mode == gui && !m.captured, line);
}

// --- an SDR video by itself: what is decided (CDVSdrAlone, CDVMenus::Wanted(), CDVMenusKeep)
static void SdrAlone()
{
  using K = CDVMenusKeep;
  // whether anything wants the transport
  for (int m = 0; m < 16; m++)
  {
    const bool menus = m & 1, video = m & 2, setting = m & 4, waits = m & 8;
    Check(CDVMenus::Wanted(menus, video, setting, waits) == (menus || waits || (video && setting)),
          "Wanted(): the menus, an SDR video whose setting is on, or one that is over and waits (" + std::to_string(m) + ")");
  }
  // why it ends, each with its own words
  auto s = Good();
  s.setting = false;
  s.sdrVideo = true;
  Check(CDVMenus::Stays(s, false, false) == Why::SDR_OFF, "its setting turned off during the video");
  s.sdrVideo = false;
  s.sdrEnded = true;
  Check(CDVMenus::Stays(s, false, false) == Why::SDR_ENDED, "the video over, and the menus not in Dolby Vision");
  s.sdrEnded = false;
  Check(CDVMenus::Stays(s, false, false) == Why::SETTING, "the menus' setting turned off, with no SDR video");
  Check(*CDVMenus::Text(Why::SDR_ENDED) && std::string(CDVMenus::Text(Why::SDR_ENDED)) != CDVMenus::Text(Why::SDR_OFF),
        "the end of the video has its own line in the log");

  // which videos it is tried in
  CDVSdrAlone a;
  Check(!a.MayStart(0) && a.MayStart(7), "it may start for a video, not for none");
  Check(!a.Ready(7), "nothing is ready before it is looked at");
  a.SetReady(7);
  Check(a.Ready(7) && !a.Ready(8) && !a.Ready(0), "ready for the video looked at, not for another");
  Check(!a.Configured(7) && !a.Ready(7), "the renderer configured: looked at again first");
  a.Declined(7);
  a.SetReady(7);
  Check(!a.MayStart(7) && !a.Ready(7) && a.MayStart(8), "one that ended it is not asked again, and the next is");
  a.Allowed(7);
  a.SetReady(7);
  Check(a.MayStart(7) && a.Ready(7), "... until the user asks for it");
  a.SetReady(0);
  Check(!a.Ready(7) && !a.Ready(0), "no longer ready");
  // configured again and again without starting: given up
  CDVSdrAlone t;
  unsigned int tried = 0;
  for (bool given = false; !given && tried < 20; tried++)
  {
    t.SetReady(9);
    given = t.Configured(9);
  }
  Check(tried == CDVSdrAlone::TRIES + 1 && !t.MayStart(9), "an output that does not start it is given up in " +
                                                               std::to_string(tried) + " configurations");
  t.SetReady(10);
  Check(!t.Configured(10) && t.MayStart(10), "... for that video only");
  for (int n = 0; n < 20; n++)
  {
    t.SetReady(11);
    Check(!t.Configured(11), "one that starts each time is never given up");
    t.Carries();
  }
  Check(!t.Configured(11) && t.MayStart(11), "a configuration that nobody asked for does not count");
  // how long the transport stays
  CDVSdrAlone w;
  Check(!w.IsOver() && !w.Waits(0, false) && !w.Waits(0, true), "nothing waits before a video");
  w.Over(10000);
  Check(w.IsOver() && w.Waits(10000 + CDVSdrAlone::END_MS - 1, false) && !w.Waits(10000 + CDVSdrAlone::END_MS, false),
        "after the last video, a moment for the change of mode");
  Check(w.Waits(10000 + CDVSdrAlone::NEXT_MS - 1, true) && !w.Waits(10000 + CDVSdrAlone::NEXT_MS, true),
        "... longer while another one opens, and not for ever");
  Check(CDVSdrAlone::END_MS >= 1000 && CDVSdrAlone::END_MS < CDVSdrAlone::NEXT_MS, "... in that order");
  w.Carries();
  Check(!w.IsOver() && !w.Waits(10001, true), "the next SDR video: nothing waits");
  w.Over(20000);
  w.GivenBack();
  Check(!w.IsOver() && !w.Waits(20001, true), "the ordinary output back: nothing waits");

  // the bits of the setting: the signals, and the mark
  const int S = K::STANDARD, L = K::LOW_LATENCY, B = K::HDMI14B;
  Check((K::SDR_ALONE & K::MASK_MAX) == 0 && K::VALUE_MAX == 127, "the mark is none of the bits of the signals");
  bool bits = true, before = true;
  for (int v = 0; v <= K::VALUE_MAX; v++)
  {
    bits = bits && K::SignalsOf(v) == (v & 119) && K::SignalsOf(K::WithSignals(v, L)) == L &&
           (K::WithSignals(v, L) & K::SDR_ALONE) == (v & K::SDR_ALONE);
    for (int m = 0; m < 4; m++)
      before = before && K::LeftOnBefore(m & 1, m & 2, v) == ((m & 1) && !(m & 2) && !(v & 8));
  }
  Check(bits, "the signals and the mark do not touch each other, at every value");
  Check(before, "LeftOnBefore(): on without the menus, and never seen on by this build, at every value");
  Check(K::LeftOnBefore(true, false, 1) && !K::LeftOnBefore(true, true, 1) && !K::LeftOnBefore(false, false, 1) &&
            !K::LeftOnBefore(true, false, 9),
        "an earlier build's setting that did nothing is turned off, once");

  // what an answer that is not yes takes back
  const auto is = [](const K::NotKept& n, bool menus, bool sdr, bool signal)
  { return n.menus == menus && n.sdrVideos == sdr && n.signal == signal; };
  Check(is(K::WhenNotKept(true, false, false, 0), true, false, false), "the menus just turned on: they go off");
  Check(is(K::WhenNotKept(true, false, true, 0), true, true, false),
        "... over an SDR video that goes out in it: both go off, so that what is on the screen ends");
  Check(is(K::WhenNotKept(false, true, true, 0), false, true, false), "the first SDR video by itself: its setting goes off");
  Check(is(K::WhenNotKept(false, true, false, 0), false, true, false), "... also where it ended as the question was open");
  Check(is(K::WhenNotKept(false, true, true, L << K::REFUSED_SHIFT), false, true, false),
        "... and where only another signal was refused");
  Check(is(K::WhenNotKept(false, true, true, S), false, false, true) &&
            is(K::WhenNotKept(true, true, true, 0), false, false, true) &&
            is(K::WhenNotKept(true, true, false, S | B), false, false, true),
        "a new signal, with others kept or the menus on: not in that signal only");
  bool ends = true;
  for (int m = 0; m < 8; m++)
    for (int mask = 0; mask <= K::MASK_MAX; mask++)
    {
      const auto n = K::WhenNotKept(m & 1, m & 2, m & 4, mask & K::MASK_MAX);
      ends = ends && (n.signal || n.sdrVideos || !(m & 4)) && (n.signal || n.menus || !(m & 1));
    }
  Check(ends, "WhenNotKept(): whatever goes out in Dolby Vision ends, at every value: a black screen never stays");

  // what is told as a setting is turned on
  using N = K::Notice;
  for (const char* rate : {"refresh", "noratemode", "mode"})
  {
    Check(K::NoticeOf(false, false, rate, false) == N::MODE && K::NoticeOf(false, false, rate, true) == N::MODE,
          std::string("the menus in a rate that does not carry it: the mode, ") + rate);
    Check(K::NoticeOf(true, false, rate, true) == N::REFRESH,
          std::string("the SDR videos, and the rate is fixed: \"Adjust display refresh rate\", ") + rate);
    Check(K::NoticeOf(true, false, rate, false) == N::NONE,
          std::string("the SDR videos, each with its own rate: nothing, ") + rate);
  }
  Check(K::NoticeOf(false, true, "", false) == N::MODE && K::NoticeOf(true, true, "", true) == N::MODE,
        "a size that does not carry it: the mode");
  for (const char* other : {"", "nodv", "settings", "link", "driver"})
    Check(K::NoticeOf(false, false, other, true) == N::NONE && K::NoticeOf(true, false, other, true) == N::NONE,
          std::string("nothing about the mode where something else keeps it away: ") + other);
}

// --- the GUI's white in Low-Latency (CDVMenus::LowLatencyWhite())
static void LowLatencyWhite()
{
  const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
  const struct
  {
    int white;
    double peak;
    int expected;
    const char* what;
  } cases[] = {
      {100, 800.0, 100, "the default white under the peak: as set"},
      {300, 1000.0, 300, "the most white under the peak: as set"},
      {300, 609.0, 300, "a white at the peak: as set"},
      {300, 400.0, 197, "a white above the peak: the most percentage within it (197 % of 203 = 399.9 cd/m2)"},
      {100, 150.0, 73, "the default white above a dim display's peak: within it"},
      {50, 30.0, 25, "never below 25 %, the setting's own floor"},
      {100, 0.0, 100, "a peak that is not known: the white as set"},
      {100, -5.0, 100, "a negative peak: the white as set"},
      {100, nan, 100, "a peak that is not a number: the white as set"},
      {100, inf, 100, "an infinite peak: the white as set"},
  };
  for (const auto& c : cases)
  {
    const int got = CDVMenus::LowLatencyWhite(c.white, c.peak);
    Check(got == c.expected, std::string("LowLatencyWhite(") + std::to_string(c.white) + ", " +
                                 std::to_string(c.peak) + ") = " + std::to_string(got) + ": " + c.what);
  }
  // within the peak at every white and every peak from 40 to 4000 cd/m2 (what the mapping takes): the largest
  // white that is not above it, never more than was set, never under 25 %
  bool ok = true;
  for (int white = 25; white <= 300; white += 5)
    for (int peak = 40; peak <= 4000; peak++)
    {
      const int w = CDVMenus::LowLatencyWhite(white, peak);
      const bool within = 2.03 * w <= peak + 1e-9 || w == 25;
      const bool largest = w == white || 2.03 * (w + 1) > peak;
      ok = ok && within && largest && w <= white && w >= 25;
    }
  Check(ok, "LowLatencyWhite(): within the peak, the largest such, never above the white set, never under 25 %");
}

// --- the question for a signal that the menus were not kept in (CDVMenusKeep)
static void Keep()
{
  using K = CDVMenusKeep;
  const int S = K::STANDARD, L = K::LOW_LATENCY, B = K::HDMI14B;
  // the bits of videoscreen.hadesdvmenuskept
  Check(K::Kept(S, S) && !K::Kept(S, L) && !K::Kept(S, B) && !K::Kept(S, 0),
        "the default (Standard) keeps them in Standard alone");
  Check(!K::Asks(S, S) && K::Asks(S, L) && K::Asks(S, B) && !K::Asks(S, 0),
        "... and asks for Low-Latency and the HDMI 1.4b signalling, never for no signal");
  Check(K::AfterAnswer(S | L | (B << K::REFUSED_SHIFT), B, false, true) == B,
        "the setting turned on, yes: kept in that signal alone, nothing else known");
  Check(K::AfterAnswer(S | L, B, false, false) == (S | L),
        "the setting turned on, anything else: the bits stay (the setting goes off)");
  const int yes = K::AfterAnswer(S, L, true, true), no = K::AfterAnswer(S, L, true, false);
  Check(yes == (S | L), "a new signal, yes: kept in it too");
  Check(K::Refused(no, L) && !K::Kept(no, L) && K::Kept(no, S) && !K::Asks(no, L),
        "a new signal, anything else: not kept in it, still kept in Standard, not asked again");
  Check(K::AfterAnswer(S, 0, true, false) == S && K::AfterAnswer(S, 0, false, true) == S,
        "no signal: nothing changes");
  Check(K::MASK_MAX == 119 && K::Kept(K::MASK_MAX, B) && K::Refused(K::MASK_MAX, B),
        "the largest value of the setting (119, as settings.xml has it)");
  Check(*K::SignalName(S) && *K::SignalName(L) && *K::SignalName(B) &&
            std::string(K::SignalName(S)) != K::SignalName(L) && std::string(K::SignalName(L)) != K::SignalName(B),
        "a name for each signal, for the log");
  // every value and every signal: asked exactly where neither kept nor not kept; an answer for a new signal
  // answers it, and only it
  bool asks = true, answers = true;
  for (int mask = 0; mask <= K::MASK_MAX; mask++)
    for (const int sig : {S, L, B})
    {
      asks = asks && K::Asks(mask, sig) == (!(mask & sig) && !((mask >> K::REFUSED_SHIFT) & sig));
      for (const bool y : {false, true})
      {
        const int a = K::AfterAnswer(mask, sig, true, y);
        answers = answers && !K::Asks(a, sig) && K::Kept(a, sig) == y && K::Refused(a, sig) == !y && a >= 0 &&
                  a <= K::MASK_MAX;
        for (const int o : {S, L, B})
          if (o != sig)
            answers = answers && K::Kept(a, o) == K::Kept(mask, o) && K::Refused(a, o) == K::Refused(mask, o);
      }
    }
  Check(asks, "Asks(): exactly where a signal is neither kept nor not kept, at every value");
  Check(answers, "AfterAnswer() for a new signal: that signal answered, the others as they were, at every value");

  // the machine: a new signal is asked about as the setting turned on is
  K k;
  k.Observe(true, 0); // (the setting on when Kodi starts: learnt)
  Check(!k.Armed(), "a setting on at start is not asked about");
  k.NewSignal(1000);
  Check(k.Armed() && k.ForSignal(), "the menus out in a signal with no answer: the question for it is armed");
  K::Input in;
  in.setting = true;
  in.live = true;
  in.liveForMs = K::SETTLE_MS - 1;
  in.nowMs = 2000;
  Check(k.Next(in) == K::Step::NOTHING, "... not asked before the display had time to switch its picture mode");
  in.liveForMs = K::SETTLE_MS;
  Check(k.Next(in) == K::Step::ASK && k.Asking() && k.ForSignal(), "... then asked, for that signal");
  k.NewSignal(3000);
  Check(k.Asking() && k.ForSignal(), "nothing changes while it is asked");
  Check(k.Answered(false, true) && !k.Asking() && !k.Armed(),
        "anything but a yes: the caller keeps them out of that signal (Answered() says the setting would go off)");
  Check(!k.Answered(true, true), "a yes keeps it");
  // the setting turned on: its own question, which a new signal does not take over
  K t;
  t.Observe(false, 0);
  t.Observe(true, 100);
  Check(t.Armed() && !t.ForSignal(), "the setting turned on: the question of the setting");
  t.NewSignal(200);
  Check(t.Armed() && !t.ForSignal(), "... which a new signal does not take over");
  // a question for a new signal dropped: the setting turned off, the menus not out in time; one not shown
  K d;
  d.Observe(true, 0);
  d.NewSignal(0);
  K::Input off;
  off.setting = false;
  off.nowMs = 10;
  Check(d.Next(off) == K::Step::DROP_OFF && !d.Armed(), "a new signal, and the setting turned off: dropped");
  d.NewSignal(0);
  K::Input late;
  late.setting = true;
  late.nowMs = K::ARMED_MAX_MS + 1;
  Check(d.Next(late) == K::Step::DROP_LATE && !d.Armed(), "... and the menus not out in time: dropped");
  d.NewSignal(0);
  K::Input hidden;
  hidden.setting = hidden.live = true;
  hidden.liveForMs = K::SETTLE_MS;
  hidden.canShow = false;
  hidden.nowMs = 1000;
  Check(d.Next(hidden) == K::Step::NOTHING, "... a question that cannot be shown: waited for");
  hidden.nowMs = 1000 + K::NOT_SHOWN_MAX_MS;
  Check(d.Next(hidden) == K::Step::REVERT_NOT_SHOWN && d.ForSignal(),
        "... then given up, for that signal (the caller keeps them out of it only)");
  d.Observe(false, 200000);
  d.Observe(true, 200100);
  Check(d.Armed() && !d.ForSignal(), "after it, the setting turned off and on: the question of the setting again");
}

int main()
{
  Decisions();
  Moves();
  LowLatencyWhite();
  Keep();
  SdrAlone();
  std::printf("changes of the display for one video played from the menus (GUI at 2160p60):\n");
  // a native Dolby Vision video
  Counts(false, "Dolby Vision at 23.976 Hz", "M24", true, Signal::DV, 2, 2);
  Counts(true, "Dolby Vision at 23.976 Hz", "M24", true, Signal::DV, 2, 0);
  Counts(false, "Dolby Vision at 60 Hz", "M60", true, Signal::DV, 2, 2);
  Counts(true, "Dolby Vision at 60 Hz", "M60", true, Signal::DV, 0, 0);
  // an HDR10 video, and an SDR one
  Counts(false, "HDR10 at 23.976 Hz", "M24", false, Signal::HDR10, 2, 2);
  Counts(true, "HDR10 at 23.976 Hz", "M24", false, Signal::HDR10, 4, 4);
  Counts(false, "SDR at 23.976 Hz", "M24", false, Signal::SDR, 2, 0);
  Counts(true, "SDR at 23.976 Hz", "M24", false, Signal::SDR, 3, 2);
  Counts(true, "SDR at 60 Hz", "M60", false, Signal::SDR, 2, 2);
  // with SDR videos in Dolby Vision too: an SDR video goes out with the menus, in the mode that Kodi chose for it
  Counts(true, "SDR at 23.976 Hz", "M24", false, Signal::SDR, 2, 0, true, true, true);
  Counts(true, "SDR at 60 Hz", "M60", false, Signal::SDR, 0, 0, true, true, true);
  // ... where its renderer does not take it: the menus end after their move, in its mode, and come back after it
  Counts(true, "SDR at 23.976 Hz, not taken", "M24", false, Signal::SDR, 4, 2, true, false, false);
  Counts(true, "SDR at 60 Hz, not taken", "M60", false, Signal::SDR, 2, 2, true, false, false);
  // ... nothing else changes: HDR10, native Dolby Vision, and SDR menus
  Counts(true, "HDR10 at 23.976 Hz", "M24", false, Signal::HDR10, 4, 4, true);
  Counts(true, "Dolby Vision at 23.976 Hz", "M24", true, Signal::DV, 2, 0, true);
  // ... but, with SDR menus, an SDR video that goes out in Dolby Vision by itself: its two changes of mode carry the
  // signal; the menus come back as they were, at any refresh rate, and the videos of a list go on in it
  Counts(false, "SDR at 23.976 Hz", "M24", false, Signal::SDR, 2, 2, true, true, true);
  Counts(false, "SDR at 23.976 Hz, not taken", "M24", false, Signal::SDR, 2, 0, true, false, false);
  Alone("M120", {"S24"}, 2, 2);
  Alone("M120", {"S60"}, 2, 2);
  Alone("M60", {"S60"}, 2, 2);
  Alone("M120", {"S24", "S24", "S60"}, 3, 2);
  Alone("M120", {"S24", "D24", "S24"}, 2, 2);
  Alone("M120", {"D24", "S60"}, 3, 2);
  Alone("M120", {"S24", "D60"}, 3, 2);
  Alone("M120", {"D24"}, 2, 2);
  Alone("M120", {"H24"}, 2, 2);
  Alone("M120", {"S24", "H24", "S24"}, 6, 6);
  Alone("M120", {"S24", "S60"}, 3, 0, false);
  // the menus in Dolby Vision Low-Latency (a display that takes only it, or the settings): the same as Standard
  const Dv LL = Dv::LOW_LATENCY, B14 = Dv::HDMI14B, STD = Dv::STANDARD;
  Counts(false, "Dolby Vision at 23.976 Hz, Low-Latency", "M24", true, Signal::DV, 2, 2, false, true, false, LL, LL);
  Counts(true, "Dolby Vision at 23.976 Hz, Low-Latency", "M24", true, Signal::DV, 2, 0, false, true, false, LL, LL);
  Counts(true, "Dolby Vision at 60 Hz, Low-Latency", "M60", true, Signal::DV, 0, 0, false, true, false, LL, LL);
  Counts(true, "HDR10 at 23.976 Hz, Low-Latency", "M24", false, Signal::HDR10, 4, 4, false, true, false, LL, LL);
  Counts(true, "SDR at 23.976 Hz, Low-Latency", "M24", false, Signal::SDR, 3, 2, false, true, false, LL, LL);
  Counts(true, "SDR at 23.976 Hz, Low-Latency", "M24", false, Signal::SDR, 2, 0, true, true, true, LL, LL);
  Counts(true, "SDR at 60 Hz, Low-Latency", "M60", false, Signal::SDR, 0, 0, true, true, true, LL, LL);
  Counts(true, "SDR at 23.976 Hz, Low-Latency, not taken", "M24", false, Signal::SDR, 4, 2, true, false, false, LL,
         LL);
  // ... and with the HDMI 1.4b signalling
  Counts(true, "Dolby Vision at 23.976 Hz, HDMI 1.4b", "M24", true, Signal::DV, 2, 0, false, true, false, B14, B14);
  Counts(true, "Dolby Vision at 60 Hz, HDMI 1.4b", "M60", true, Signal::DV, 0, 0, false, true, false, B14, B14);
  Counts(true, "SDR at 23.976 Hz, HDMI 1.4b", "M24", false, Signal::SDR, 2, 0, true, true, true, B14, B14);
  // a video whose signal is not the one that the menus went out in (the settings or the display changed while
  // they went out): the menus end as it starts, it goes out in its own signal, and they come back in it after it
  Counts(true, "Dolby Vision at 23.976 Hz, Standard to LL", "M24", true, Signal::DV, 3, 2, false, true, false, STD,
         LL);
  Counts(true, "Dolby Vision at 60 Hz, Standard to LL", "M60", true, Signal::DV, 2, 2, false, true, false, STD, LL);
  Counts(true, "Dolby Vision at 60 Hz, LL to Standard", "M60", true, Signal::DV, 2, 2, false, true, false, LL, STD);
  Counts(true, "Dolby Vision at 60 Hz, Standard to 1.4b", "M60", true, Signal::DV, 2, 2, false, true, false, STD,
         B14);
  // (an SDR video starts Dolby Vision again by itself, in its own signal: with its change of mode, or a moment later)
  Counts(true, "SDR at 23.976 Hz, Standard to LL", "M24", false, Signal::SDR, 3, 2, true, true, true, STD, LL);
  Counts(true, "SDR at 60 Hz, Standard to LL", "M60", false, Signal::SDR, 2, 2, true, true, true, STD, LL);
  std::printf("%s: %d checks, %d failed\n", g_failures ? "FAILED" : "ALL PASSED", g_checks, g_failures);
  return g_failures ? 1 : 0;
}
