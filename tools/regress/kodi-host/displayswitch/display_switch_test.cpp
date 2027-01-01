/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * LibreELEC Hades: host test of the key that puts the picture on the next display (ACTION_SWITCH_DISPLAY).
 * 1. The steps by themselves (windowing/gbm/DisplaySwitch.h): which display is next, and when each step is due.
 * 2. The whole way on a simulated PC with a TV, a projector and a headset (display_switch_stubs.h), with the code of
 *    Kodi: WinSystemGbmDisplaySwitch.cpp, and the functions of VideoPlayer.cpp on a thread of their own. The film
 *    closes before the output moves and opens on the new display at its time; nothing moves under a video; nobody
 *    before the new display, a display that goes, a driver that says no: the picture is back where it was; the
 *    Monitor setting stays; the notices name the displays (the texts of strings.po).
 * The status files of /sys/class/drm are read from a folder (SYS), made here.
 */
#include "display_switch_stubs.h"

using namespace KODI::WINDOWING::GBM;
#include "display_switch_player.inc" // LeaveDisplay() .. WaitForDisplay() of VideoPlayer.cpp
#include "display_switch_steps.inc" // WinSystemGbmDisplaySwitch.cpp without its includes

#include <filesystem>
#include <sstream>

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

static void Connected(const std::string& output, bool there)
{
  const std::string folder = std::string(SYS) + "card0-" + output;
  std::filesystem::create_directories(folder);
  std::ofstream(folder + "/status") << (there ? "connected\n" : "disconnected\n");
}

static CWinSystemGbm& Gbm() { return *CServiceBroker::winSystem; }

// One pass of the application thread: the messages, then the frame
void Frame()
{
  auto& posted = CServiceBroker::messenger->posted;
  for (size_t n = posted.size(); n > 0 && !posted.empty(); --n)
  {
    auto* call = posted.front();
    posted.pop_front();
    call->callback(call->userptr);
  }
  Gbm().TickDisplaySwitch();
  // (the menus take HDR as soon as they may: Hdr10MenusState(), DVMenusState())
  if (Gbm().menusSetting && !Gbm().menusHdr && !g_pc.video && !Gbm().OutputMoveBlocked() && !Gbm().DisplaySwitching())
    Gbm().menusHdr = g_pc.modeset = true;
  {
    std::unique_lock lock(g_pcLock);
    if (g_pc.endsIn > 0)
      --g_pc.endsIn;
  }
  if (g_pc.modeset)
    g_pc.modeset = false;
  else if (Gbm().m_dispReset)
    Gbm().m_dispReset = false;
  std::this_thread::sleep_for(1ms);
}
// ... until the switch is over, or for so many of them
static void Frames(int most = 0)
{
  const auto end = std::chrono::steady_clock::now() + 3s;
  const auto goesOn = [&end] { return Gbm().m_displaySwitch.Active() && std::chrono::steady_clock::now() < end; };
  for (int i = 0; most ? i < most : i < 3 || goesOn(); ++i)
    Frame();
}

static std::shared_ptr<CVideoPlayer> Film()
{
  auto film = std::make_shared<CVideoPlayer>();
  auto& player = CServiceBroker::components->player;
  player->player = player->video = film;
  g_pc.video = g_pc.videoMode = g_pc.rate = true;
  film->Run();
  return film;
}

static void Start(const Strings& strings)
{
  using A = CGUIDialogYesNo::Answer;
  CServiceBroker::components.reset();
  CServiceBroker::winSystem = std::make_unique<CWinSystemGbm>();
  CServiceBroker::components = std::make_unique<Components>();
  CServiceBroker::messenger = std::make_shared<Messenger>();
  CServiceBroker::gui = std::make_unique<CGUIComponent>();
  CServiceBroker::resources.strings = strings;
  CGUIDialogKaiToast::told.clear();
  CGUIDialogYesNo::asked.clear();
  CGUIDialogYesNo::answer = A::STAY;
  CGUIDialogYesNo::meanwhile = nullptr;
  g_pc = {};
  for (const auto& [name, model, headset] :
       {std::tuple{"HDMI-A-1", "LG TV SSCR2", false}, {"DP-1", "", false}, {"HDMI-A-2", "EPSON PJ", false},
        {"DP-2", "Headset", true}})
  {
    DRMOutput output;
    output.name = name;
    output.device = "nvidia-drm";
    output.connected = true;
    output.nonDesktop = headset;
    output.model = model;
    Gbm().m_DRM->outputs.push_back(output);
    Gbm().m_DRM->connectors.push_back(std::make_unique<CDRMConnector>(CDRMConnector{name}));
    Connected(name, std::string(name) != "DP-1");
  }
}

static std::string Log()
{
  std::unique_lock lock(g_pcLock);
  std::string all;
  for (const auto& line : g_pc.log)
    all += (all.empty() ? "" : "; ") + line;
  return all;
}
static bool Until(const std::function<bool()>& done)
{
  for (int i = 0; i < 3000 && !done(); ++i)
    std::this_thread::sleep_for(1ms);
  return done();
}
static std::string Told() { return CGUIDialogKaiToast::told.empty() ? "" : CGUIDialogKaiToast::told.back(); }

static void Steps()
{
  using namespace DISPLAY_SWITCH;
  Check(NextOutput({{true}, {false}, {true}}, 0) == 2, "the next output with a display");
  Check(NextOutput({{true}, {false}, {true}}, 2) == 0, "... around the end");
  Check(NextOutput({{true}, {true}, {true}}, 1) == 2, "... in the order of the card");
  Check(NextOutput({{true}, {true, true}}, 0) == -1, "a headset is no display for this");
  Check(NextOutput({{true}, {false}}, 0) == -1, "no other display");
  Check(NextOutput({{false}, {true}}, 0) == 1, "from an output whose display went");
  Check(NextOutput({{true}, {true}}, -1) == -1 && NextOutput({}, 0) == -1, "no output in use");

  Facts f;
  const auto tick = [&f](CDisplaySwitch& s, int64_t now)
  {
    f.now = now;
    return s.Tick(f);
  };
  // the film that does not close (its thread waits for the network): given up, and let go
  {
    CDisplaySwitch s;
    f = {};
    f.playing = true;
    s.Start(1000, true);
    Check(tick(s, 1000 + CLOSE_MS - 1) == Do::WAIT, "a film has its time to close");
    Check(tick(s, 1000 + CLOSE_MS) == Do::GIVE_UP && s.Active(), "... and no more");
    Do last = Do::WAIT;
    for (int i = 0; i < 10 && last == Do::WAIT; ++i)
      last = tick(s, 20000 + i);
    Check(last == Do::OPEN && !s.Active(), "... it plays on");
  }
  // what is left of a film stays on the output: given up; on the way back, a start of Kodi
  {
    CDisplaySwitch s;
    f = {};
    f.outputBusy = true;
    s.Start(0, false);
    Check(s.WaitsForOutput() && tick(s, END_MS - 1) == Do::WAIT, "the output has its time to be free");
    Check(tick(s, END_MS) == Do::GIVE_UP, "... and no more");
    CDisplaySwitch back;
    f = {};
    back.Start(0, false);
    for (int i = 0; i < END_FRAMES; ++i)
      tick(back, i);
    Check(back.HasMoved(Moved::MOVED, false, 5) == Do::ASK && back.Asks(), "a display not seen: asked");
    back.Answered(false, false, 6);
    f.outputBusy = true;
    Check(back.GoesBack() && tick(back, 6 + END_MS) == Do::RESTART && !back.Active(),
          "no way back: a start of Kodi, not a display that nobody sees");
  }
  // a change of mode that is on its way is waited for, before the move and before the film opens
  {
    CDisplaySwitch s;
    f = {};
    f.playing = f.closed = f.modeChange = true;
    s.Start(0, true);
    Check(tick(s, 1) == Do::LEAVE, "closed: the output goes back to the interface");
    for (int i = 0; i < 10; ++i)
      Check(tick(s, 2 + i) == Do::WAIT, "no move while a change of mode is on its way");
    f.modeChange = false;
    Check(tick(s, 20) == Do::MOVE, "the move");
    Check(s.HasMoved(Moved::MOVED, true, 20) == Do::WAIT, "a display that was seen: nothing asked");
    f.displayWait = true;
    Check(tick(s, 21) == Do::WAIT && tick(s, 22) == Do::WAIT && tick(s, 23) == Do::WAIT &&
              tick(s, 24) == Do::WAIT,
          "the film waits for the display");
    Check(tick(s, 20 + SETTLE_MS) == Do::OPEN, "... not longer than a film that starts");
  }
  // frames of the interface before the move
  {
    CDisplaySwitch s;
    f = {};
    s.Start(0, false);
    int frames = 1;
    while (tick(s, frames) != Do::MOVE && frames < 50)
      ++frames;
    Check(frames == END_FRAMES, "the interface is on the output for some frames first");
    Check(s.HasMoved(Moved::LOST, true, 9) == Do::RESTART && !s.Active(), "neither way went: a start of Kodi");
  }
  Check(CDisplaySwitch().Again() == Do::WAIT, "nothing to answer while there is no question");
}

static void Whole(const Strings& strings)
{
  using A = CGUIDialogYesNo::Answer;
  const std::string film = "video closes; sound closes; the renderer goes; the mode of the interface; ";
  const std::string opens = "the demuxer looks at the display; video 0 opens on ";
  const auto reopened = [](const std::shared_ptr<CVideoPlayer>& f)
  { return Until([&] { return f->seeks == 1; }); };

  // the menus: the projector, asked once; back to the TV with nothing asked; the projector again, nothing asked
  g_files.clear();
  Start(strings);
  Check(Gbm().SwitchDisplayLabel() == "Show on EPSON PJ", "the entry of the power menu names the display: " +
                                                              Gbm().SwitchDisplayLabel());
  Gbm().SwitchDisplay();
  Frames();
  Check(g_pc.output == 2 && Log() == "moves to HDMI-A-2", "the menus go to the projector: " + Log());
  Check(CGUIDialogYesNo::asked ==
            std::vector<std::string>{"The picture is now on EPSON PJ. Does it look right? Without an answer, it "
                                     "returns to LG TV SSCR2 in 60 seconds."},
        "asked once, with the names of the displays");
  Check(Gbm().m_monitorSetting == "HDMI-A-2 (nvidia-drm)" && Gbm().m_displayWatch->asked == Gbm().m_monitorSetting,
        "what follows the displays keeps Kodi there");
  Check(CGUIDialogKaiToast::told.empty(), "no notice where all goes well");
  std::this_thread::sleep_for(5ms);
  Check(Gbm().SwitchDisplayLabel() == "Show on LG TV SSCR2", "... and the entry names the TV then");
  Gbm().SwitchDisplay();
  Frames();
  Gbm().SwitchDisplay();
  Frames();
  Check(g_pc.output == 2 && CGUIDialogYesNo::asked.size() == 1, "there and back: nothing asked again");
  Start(strings);
  Gbm().SwitchDisplay();
  Frames();
  Check(g_pc.output == 2 && CGUIDialogYesNo::asked.empty(), "... nor after a start of Kodi");

  // ... with the menus in HDR, which they leave for it, and take again when it is over
  g_files.clear();
  Start(strings);
  Gbm().menusSetting = true;
  Frames(5);
  Check(Gbm().menusHdr, "the menus are in HDR");
  Gbm().SwitchDisplay();
  Frames();
  Frames(5);
  Check(g_pc.output == 2 && Log() == "moves to HDMI-A-2" && Gbm().menusHdr, "menus in HDR go along: " + Log());

  // a film: closed before the move, opened after it at its time
  g_files.clear();
  Start(strings);
  {
    auto f = Film();
    Gbm().SwitchDisplay();
    // (asked of the player meanwhile: after the seek to its time)
    f->m_messenger.Put(std::make_shared<CDVDMsg>(CDVDMsg::OTHER));
    Frames();
    Check(reopened(f), "the film opens again");
    Check(Log() == film + "moves to HDMI-A-2; " + opens + "2; sound 1 opens on 2; accurate seek to 61234",
          "a film goes along: " + Log());
    Check(g_pc.output == 2 && f->m_displayLeave == CVideoPlayer::DisplayLeave::NO && !Gbm().m_DRM->askedKernel,
          "... and the kernel is not asked for the displays while it plays");
    // the display is known now
    f->seeks = 0;
    g_pc.log.clear();
    CGUIDialogYesNo::asked.clear();
    Gbm().SwitchDisplay();
    Frames();
    Check(reopened(f) && g_pc.output == 0 && CGUIDialogYesNo::asked.empty(), "... and back again");
  }

  // nobody before the projector; "Go back"; the key again; the projector goes: back on the TV with the film
  for (const A answer : {A::NOBODY, A::BACK, A::KEY_AGAIN, A::DISPLAY_GOES})
  {
    const std::string who = answer == A::NOBODY      ? "nobody answers: "
                            : answer == A::BACK      ? "Go back: "
                            : answer == A::KEY_AGAIN ? "the key again: "
                                                     : "the display goes: ";
    g_files.clear();
    Start(strings);
    auto f = Film();
    CGUIDialogYesNo::answer = answer;
    if (answer == A::KEY_AGAIN)
      CGUIDialogYesNo::meanwhile = [] { Gbm().SwitchDisplay(); };
    if (answer == A::DISPLAY_GOES)
      CGUIDialogYesNo::meanwhile = [] { Connected("HDMI-A-2", false); };
    Gbm().SwitchDisplay();
    Frames();
    reopened(f);
    Check(Log() == film + "moves to HDMI-A-2; moves to HDMI-A-1; " + opens +
                       "0; sound 1 opens on 0; accurate seek to 61234",
          who + "the film is back: " + Log());
    Check(CGUIDialogYesNo::closed == (answer == A::KEY_AGAIN || answer == A::DISPLAY_GOES),
          who + "the question ends then, not after its time");
    Check(Gbm().m_monitorSetting == "HDMI-A-1" && Gbm().m_displayWatch->asked == "HDMI-A-1",
          who + "what follows the displays is as it was");
    Check(Told() == (answer == A::NOBODY || answer == A::DISPLAY_GOES
                         ? "Nobody answered on EPSON PJ, so the picture is back on LG TV SSCR2."
                         : ""),
          who + "the notice: " + Told());
    Check(!CGUIDialogYesNo::it->running && CServiceBroker::components->power->woken == 1,
          who + "the question is closed, and the display awake");
    CGUIDialogYesNo::meanwhile = nullptr;
    CGUIDialogYesNo::asked.clear();
    CGUIDialogYesNo::answer = A::STAY;
    Connected("HDMI-A-2", true);
    Gbm().SwitchDisplay();
    Frames();
    Check(CGUIDialogYesNo::asked.size() == 1, who + "asked again the next time");
  }

  // the driver says no: the film plays on where it was
  g_files.clear();
  Start(strings);
  {
    auto f = Film();
    Gbm().refuses = {CWinSystemGbm::OutputMoved::STAYED};
    Gbm().SwitchDisplay();
    Frames();
    Check(reopened(f) && g_pc.output == 0 && g_pc.video && Gbm().m_monitorSetting == "HDMI-A-1" &&
              Gbm().m_displayWatch->asked.empty(),
          "refused: the film opens where it was");
    Check(Told() == "EPSON PJ did not accept the picture. It stays on LG TV SSCR2.",
          "... and it is said: " + Told());
  }
  // ... the way back too: a start of Kodi
  g_files.clear();
  Start(strings);
  CGUIDialogYesNo::answer = A::NOBODY;
  Gbm().refuses = {CWinSystemGbm::OutputMoved::MOVED, CWinSystemGbm::OutputMoved::STAYED};
  Gbm().SwitchDisplay();
  Frames();
  Check(CServiceBroker::messenger->restarted, "no way back to the TV: a start of Kodi takes it");

  // the film is stopped, or its player ends, on the way
  g_files.clear();
  Start(strings);
  {
    auto f = Film();
    CGUIDialogYesNo::meanwhile = []
    { CServiceBroker::components->player->player = CServiceBroker::components->player->video = nullptr; };
    Gbm().SwitchDisplay();
    Frames();
    Check(g_pc.output == 2 && !Gbm().m_displaySwitch.Active() && Log().find("opens") == std::string::npos,
          "a film stopped meanwhile does not open again: " + Log());
  }

  // a film started from a phone under the question that nobody answers: it goes back too; a game ends
  g_files.clear();
  Start(strings);
  {
    std::shared_ptr<CVideoPlayer> f;
    CGUIDialogYesNo::answer = A::NOBODY;
    CGUIDialogYesNo::meanwhile = [&f] { f = Film(); };
    Gbm().SwitchDisplay();
    Frames();
    if (f)
      reopened(f);
    Check(g_pc.output == 0 && !CServiceBroker::messenger->restarted &&
              Log() == "moves to HDMI-A-2; " + film + "moves to HDMI-A-1; " + opens +
                           "0; sound 1 opens on 0; accurate seek to 61234",
          "a film started meanwhile goes back too: " + Log());
  }
  Start(strings);
  CGUIDialogYesNo::answer = A::NOBODY;
  CGUIDialogYesNo::meanwhile = []
  { CServiceBroker::components->player->player = std::make_shared<IPlayer>(); };
  Gbm().SwitchDisplay();
  Frames();
  Check(CServiceBroker::messenger->stopped && g_pc.output == 0, "... and a game is ended");

  // its thread waits for the network: given up in time, it plays on and does not leave later
  g_files.clear();
  Start(strings);
  {
    auto f = Film();
    f->m_busy = true;
    Gbm().SwitchDisplay();
    Frames(20);
    Check(Gbm().m_displaySwitch.Active() && g_pc.output == 0, "waited for");
    CServiceBroker::components->player->TakeDisplay();
    f->m_busy = false;
    std::this_thread::sleep_for(20ms);
    Check(Log().empty() && f->m_displayLeave == CVideoPlayer::DisplayLeave::NO,
          "given up: nothing closes later: " + Log());
  }

  // what is refused, with the reason
  for (const int what : {0, 1, 2, 3, 4})
  {
    g_files.clear();
    Start(strings);
    std::shared_ptr<CVideoPlayer> f;
    std::string says;
    if (what == 0)
    {
      f = Film();
      f->m_menu = true;
      says = strings.Get(66487);
    }
    else if (what == 1)
    {
      CServiceBroker::components->player->player = std::make_shared<IPlayer>(); // a game
      says = strings.Get(66487);
    }
    else if (what == 2)
    {
      Gbm().gfx.stereo = RenderStereoMode::SPLIT_HORIZONTAL;
      says = strings.Get(66488);
    }
    else if (what == 3)
    {
      Connected("HDMI-A-2", false);
      says = strings.Get(66484);
      Check(Gbm().SwitchDisplayLabel().empty(), "one display: no entry in the power menu");
    }
    else
      CServiceBroker::gui->windows.question.running = true;
    Gbm().SwitchDisplay();
    Frames();
    Check(!Gbm().m_displaySwitch.Active() && Log().empty() && Told() == says,
          "refused " + std::to_string(what) + ": " + Told() + " / " + Log());
  }

  // two displays of one model: told by their outputs, and the second one is asked about too, once; a display plugged in
  // while a film plays, of which Kodi has read nothing yet: by its output
  g_files.clear();
  Start(strings);
  Gbm().m_DRM->outputs[2].model = "LG TV SSCR2";
  Check(Gbm().SwitchDisplayLabel() == "Show on LG TV SSCR2 (HDMI-A-2)",
        "two of a model: " + Gbm().SwitchDisplayLabel());
  Gbm().SwitchDisplay();
  Frames();
  Check(g_pc.output == 2 && CGUIDialogYesNo::asked.size() == 1, "two of a model: the second one is asked about");
  for (int i = 0; i < 2; ++i)
  {
    Gbm().SwitchDisplay();
    Frames();
  }
  Check(g_pc.output == 2 && CGUIDialogYesNo::asked.size() == 1, "... once");
  Start(strings);
  Connected("DP-1", true);
  Check(Gbm().SwitchDisplayLabel() == "Show on DP-1", "one that was just plugged in: " + Gbm().SwitchDisplayLabel());
}

int main(int argc, char** argv)
{
  // the texts of the user, as strings.po has them
  Strings strings;
  std::ifstream po(argc > 1 ? argv[1] : "");
  std::string line;
  uint32_t id = 0;
  while (std::getline(po, line))
  {
    if (line.rfind("msgctxt \"#", 0) == 0)
      id = static_cast<uint32_t>(std::stoul(line.substr(10)));
    else if (line.rfind("msgid \"", 0) == 0 && id >= 66481 && id <= 66488)
      strings.texts[id] = line.substr(7, line.size() - 8);
  }
  Check(strings.texts.size() == 8, "the texts are in strings.po");
  Steps();
  Whole(strings);
  CServiceBroker::components.reset();
  CServiceBroker::messenger.reset();
  std::printf("%d checks, %d failures\n%s\n", g_checks, g_failures, g_failures ? "FAILED" : "PASSED");
  std::fflush(stdout);
  return g_failures ? 1 : 0;
}
