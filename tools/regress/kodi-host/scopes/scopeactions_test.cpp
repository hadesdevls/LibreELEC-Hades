/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Real built-in dispatch, dialog control, fullscreen back actions and service
// lifetime. Stand-ins for the window system, the player, rendering and workers.
#include <atomic>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <utility>

#define HAVE_DVBRIDGE 1

enum
{
  WINDOW_FULLSCREEN_VIDEO = 1, WINDOW_DIALOG_HADES_SCOPES,
  WINDOW_DIALOG_PLAYER_PROCESS_INFO, WINDOW_DIALOG_HADES_PLAYER_INFO,
  ACTION_NAV_BACK, ACTION_PREVIOUS_MENU, ACTION_SHOW_GUI, ACTION_SHOW_OSD, ACTION_TRIGGER_OSD,
  ACTION_MOUSE_MOVE, ACTION_MOUSE_LEFT_CLICK, ACTION_STOP, ACTION_SEEK, ACTION_PAUSE, ACTION_SELECT_ITEM
};
struct CAction
{
  int id;
  int GetID() const { return id; }
  int GetAmount(int) const { return 0; }
};

struct Environment
{
  bool enabled = true, setting = true, window = true, gui = true, loaded = true;
  bool video = true, full = true, discMenu = false, modal = false, modalClosing = false;
  int previous = 0, osd = 0, opens = 0, closes = 0, starts = 0, stops = 0, redraws = 0;
  int writes = 0, probes = 0, deinit = 0, frames = 0;
} env;

class CGUIDialogHadesScopes;
struct CGUIDialog;
struct CHadesPanelActions { static void Analyser(); };
struct CApplicationPlayer
{
  bool IsPlayingVideo() const { return env.video; }
  bool IsInMenu() const { return env.discMenu; }
};
struct Services
{
  template<class T> T* GetComponent() { static T p; return &p; }
  Services* GetSettings() { return this; }
  bool GetSetting(const char*) const { return env.setting; }
  bool GetBool(const char*) const { return env.enabled; }
  Services& GetWindowManager() { return *this; }
  int GetActiveWindow() const { return env.full ? WINDOW_FULLSCREEN_VIDEO : 0; }
  template<class T> T* GetWindow(int id)
  {
    ++env.probes;
    static T dialog;
    return env.window && id == WINDOW_DIALOG_HADES_SCOPES ? &dialog : nullptr;
  }
  CGUIDialog* GetDialog(int id);
  bool HasModalDialog(bool ignoreClosing) const
  {
    return env.modal && (!ignoreClosing || !env.modalClosing);
  }
  void PreviousWindow() { ++env.previous; }
  bool IsProcessThread() const { return true; }
} services;
namespace CServiceBroker
{
Services* GetSettingsComponent() { return &services; }
Services* GetGUI() { return env.gui ? &services : nullptr; }
Services& GetAppComponents() { return services; }
Services* GetAppMessenger() { return &services; }
} // namespace CServiceBroker

namespace HADES_SCOPES
{
enum class WaveMode { LUMA, RGB, PARADE };
enum class State { WAITING, MEASURED, NO_COMPUTE, OWN_PLANE, STOPPED };
struct Shown
{
  WaveMode mode = WaveMode::LUMA;
  State state = State::WAITING;
  bool hasInput = false, late = false;
  struct Signal { bool Hdr() const { return false; } } output;
  int generation = 0;
};
struct Drawer
{
  std::atomic<WaveMode> m_mode{WaveMode::LUMA};
  std::atomic<unsigned> m_for{0};
  void Redraw() { ++env.redraws; }
  void Start() { ++env.starts; }
  void Stop() { ++env.stops; }
};
struct Cadence {};
struct Service
{
  bool open = false, saidLate = false, failed = false;
  std::string why, contexts;
  int gpuSum = 0, cpuSum = 0, timed = 0, back = 0;
  Cadence cadence;
  Drawer drawer;
};
Service& Get() { static Service s; return s; }
bool g_active = false;
void LetGo(Service&) { g_active = false; }
void Log(Service&, const char*) {}
void EndFrame(Service&) {}
bool Take(Shown&, int) { return false; }
const int LOGINFO = 0;
struct CLog { template <typename... Args> static void Log(int, const char*, Args...) {} };
namespace DRAW { enum { GAMUT_709, GAMUT_P3, GAMUT_2020, INPUT, LUMA, AVERAGE, IN_PEAK }; }
} // namespace HADES_SCOPES
using namespace HADES_SCOPES;

namespace StringUtils
{
template <typename... Args> std::string Format(const std::string& text, Args...) { return text; }
}
int Colour(int value) { return value; }
std::string Text(int id) { return std::to_string(id); }
struct CGUIDialog
{
  bool m_active = false, m_closing = false, m_windowLoaded = false;
  bool IsDialogRunning() const { return m_active; }
  void Close() { m_closing = true; }
  void OnInitWindow() {}
  void OnDeinitWindow(int) { m_active = m_closing = false; ++env.deinit; }
  void FrameMove() { ++env.frames; }
};
// the player information: Estuary's (0), and that of a skin without one (1)
CGUIDialog playerInformation[2];
CGUIDialog* Services::GetDialog(int id)
{
  return id == WINDOW_DIALOG_PLAYER_PROCESS_INFO ? &playerInformation[0]
         : id == WINDOW_DIALOG_HADES_PLAYER_INFO ? &playerInformation[1]
                                                 : nullptr;
}
class CGUIDialogHadesScopes : public CGUIDialog
{
public:
#include <scopedecl.inc>
  bool CanBeActivated() const;
  static constexpr const char* SETTING = "videoplayer.hadesscopes";
  int m_generation = 0;
  bool m_changed = false;
  struct Texture { void reset() {} };
  struct Graph { Texture texture; } m_graphs[4], m_marks;
  std::map<std::string, std::string> props;
  void SetProperty(const std::string& key, const std::string& value)
  {
    if (key == "hades.scopes.mode" || key == "hades.scopes.measurement")
      ++env.writes;
    props[key] = value;
  }
  void Words(const Shown& shown);
  void Show(const Shown& shown) { Words(shown); }
  void OnInitWindow();
  void OnDeinitWindow(int);
  void FrameMove();
  void Open()
  {
    if (m_active && !m_closing)
      return;
    ++env.opens;
    m_active = true;
    m_closing = false;
    m_windowLoaded = env.loaded;
    OnInitWindow();
  }
  void Close(bool force = false)
  {
    if (!m_active)
      return;
    ++env.closes;
    m_closing = true;
    if (force)
      Finish();
  }
  void Finish()
  {
    if (m_active && m_closing)
      OnDeinitWindow(0);
  }
#include <scopefields.inc>
};
struct CGUIWindow
{
  bool OnAction(const CAction&);
  bool OnBack(int);
};
struct CGUIWindowFullScreen : CGUIWindow
{
  bool OnAction(const CAction&);
  void ToggleOSD() { ++env.osd; }
  void TriggerOSD() { ++env.osd; }
};

#include <scopeactions.inc>

static int failures = 0;
void Check(bool cond, const char* label)
{
  std::printf("%s: %s\n", cond ? "ok" : "FAIL", label);
  if (!cond)
    ++failures;
}

int main()
{
  auto& d = *services.GetWindow<CGUIDialogHadesScopes>(WINDOW_DIALOG_HADES_SCOPES);
  CGUIWindowFullScreen full;
  auto action = [&](int id) { return full.OnAction(CAction{id}); };
  auto reset = [&]() {
    if (d.m_active)
      d.Close(true);
    env = {};
  };
  auto cycle = [] { Command("hadesscopes"); };
  auto running = [&] { return d.m_active && !d.m_closing && Get().open && g_active; };
  auto off = [&] { return !d.m_active && !Get().open && !g_active; };

  env.enabled = false;
  cycle();
  Check(off() && !d.CanBeActivated() && !env.starts, "disabled by default");
  reset();
  Check(action(ACTION_NAV_BACK) && env.previous == 1 && off(), "back without analyzer");
  cycle();
  Check(running() && Mode() == WaveMode::LUMA && env.starts == 1, "cycle starts on luma");
  cycle();
  Check(running() && Mode() == WaveMode::RGB, "cycle to RGB");
  cycle();
  Check(running() && Mode() == WaveMode::PARADE, "cycle to parade");
  cycle();
  Check(d.m_closing && env.closes == 1 && !env.stops, "cycle starts animated close");
  cycle();
  Check(running() && Mode() == WaveMode::LUMA && env.starts == 1, "cycle reopens during fade on luma");
  reset();
  auto back = [&](int key) {
    reset();
    cycle();
    const bool taken = action(key);
    return taken && env.previous == 0 && d.m_closing && env.closes == 1;
  };
  Check(back(ACTION_NAV_BACK), "back dismisses without leaving video");
  Check(back(ACTION_PREVIOUS_MENU), "previous menu dismisses without leaving video");
  Check(back(ACTION_SHOW_GUI), "escape dismisses without leaving video");
  Check(action(ACTION_SHOW_GUI) && !env.previous && env.closes == 1, "repeat during fade stays in video");
  d.Finish();
  Check(off() && env.stops == 1 && action(ACTION_NAV_BACK) && env.previous == 1, "next back works after fade");
  reset();
  cycle();
  env.discMenu = true;
  Check(action(ACTION_NAV_BACK) && env.previous == 1 && running(), "disc navigation unchanged");
  env.discMenu = false;
  env.modal = true;
  Check(action(ACTION_SHOW_GUI) && env.previous == 2 && running(), "modal fallthrough unchanged");
  env.modalClosing = true;
  Check(action(ACTION_NAV_BACK) && env.previous == 3 && running(), "closing modal retains back");
  env.modal = env.modalClosing = false;
  const int probes = env.probes;
  Check(!action(ACTION_PAUSE) && !action(ACTION_STOP) && !action(ACTION_SEEK) &&
            !action(ACTION_SELECT_ITEM) && running() && env.probes == probes,
        "other playback controls never query analyzer");
  Check(action(ACTION_SHOW_OSD) && action(ACTION_TRIGGER_OSD) && env.osd == 2 && running(),
        "OSD retains player actions");
  env.video = false;
  d.FrameMove();
  d.Finish();
  Check(off() && env.stops == 1, "playback end closes overlay");
  reset();
  env.loaded = false;
  cycle();
  Check(off() && env.starts == 0, "missing layout does not start worker");
  reset();
  auto mode = [&]() { return d.props["hades.scopes.mode"]; };
  auto state = [&]() { return d.props["hades.scopes.measurement"]; };
  auto title = [&]() { return d.props["hades.scopes.waveform"]; };
  auto command = [](const char* suffix) { Command(std::string("hadesscopes") + suffix); };
  auto attempt = [&]() {
    for (const char* key : {"open", "luma", "rgb", "parade", "close"})
      command(key);
    return off() && env.starts == 0 && env.redraws == 0 && env.closes == 0;
  };
  env.enabled = false;
  Check(attempt(), "commands respect the expert setting");
  reset();
  env.setting = false;
  Check(attempt(), "absent setting");
  reset();
  env.video = false;
  Check(attempt(), "audio alone");
  reset();
  env.full = false;
  Check(attempt(), "not full-screen video");
  reset();
  env.gui = false;
  Check(attempt(), "no GUI");
  reset();
  env.window = false;
  Check(attempt(), "no dialog");
  reset();
  command("close");
  command("rgbextra");
  command("rgb ");
  Check(off() && !env.starts && !env.closes, "close and unknown commands cannot open");
  command("open");
  Check(running() && env.starts == 1 && mode() == "luma" && title() == "60755" && state() == "waiting",
        "open publishes luma before measurements");
  command("open");
  command("luma");
  Check(env.opens == 1 && env.starts == 1 && !env.redraws && env.writes == 2,
        "open and same view have no extra work");
  command("rgb");
  Check(Mode() == WaveMode::RGB && mode() == "rgb" && title() == "60756",
        "select RGB while waiting");
  command("open");
  command("rgb");
  Check(Mode() == WaveMode::RGB && env.redraws == 1 && env.writes == 3 && env.opens == 1,
        "open preserves RGB and repeated RGB is idle");
  Shown measured;
  measured.mode = WaveMode::RGB;
  measured.state = State::MEASURED;
  d.Show(measured);
  const int before = env.writes;
  for (int i = 0; i < 32; ++i)
    d.Show(measured);
  Check(state() == "measured" && mode() == "rgb" && env.writes == before,
        "same measurement status does not republish control properties");
  measured.late = true;
  d.Show(measured);
  Check(state() == "late", "late measurements are identifiable");
  command("parade");
  Check(state() == "waiting" && mode() == "parade" && title() == "60756",
        "pending view keeps the title of the last drawing");
  command("luma");
  Check(state() == "waiting" && mode() == "luma" && title() == "60756",
        "rapid selection cannot relabel the old graph");
  d.Show(measured);
  Check(state() == "waiting" && mode() == "luma" && title() == "60756",
        "late drawing cannot override the current selection");
  measured.late = false;
  measured.mode = WaveMode::LUMA;
  d.Show(measured);
  Check(state() == "measured" && title() == "60755", "matching drawing is published");
  measured.state = State::NO_COMPUTE;
  d.Show(measured);
  Check(state() == "no-compute", "missing compute can be reported");
  measured.state = State::OWN_PLANE;
  d.Show(measured);
  command("parade");
  Check(mode() == "parade" && state() == "separate-plane" && title() == "60757",
        "video on another plane has no waveform");
  measured.state = State::STOPPED;
  d.Show(measured);
  Check(state() == "stopped" && title() == "60757", "cost stop differs from a closed dialog");
  env.modal = true;
  command("close");
  command("close");
  Check(d.m_closing && env.closes == 1 && !env.stops && env.starts == 1, "explicit close is idempotent");
  command("rgb");
  Check(running() && mode() == "rgb" && Mode() == WaveMode::RGB && env.starts == 1,
        "reopen during close selects RGB without another worker");
  command("close");
  d.Finish();
  command("close");
  Check(off() && env.stops == 1 && mode().empty() && state().empty() && env.closes == 2,
        "close clears both properties and stops once");
  reset();
  command("parade");
  Check(running() && Mode() == WaveMode::PARADE && mode() == "parade" && env.redraws == 0,
        "direct parade from closed starts in the requested mode");
  cycle();
  d.Finish();
  Check(off(), "cycle after direct parade closes");
  command("rgb");
  Check(running() && Mode() == WaveMode::RGB && mode() == "rgb" && !env.redraws,
        "direct RGB from closed");
  cycle();
  Check(running() && Mode() == WaveMode::PARADE && mode() == "parade", "cycle after direct RGB");
  env.enabled = false;
  command("luma");
  Check(Mode() == WaveMode::PARADE && env.redraws == 1, "disabled command cannot change the view");
  d.FrameMove();
  d.Finish();
  Check(off() && mode().empty() && state().empty(), "disabling setting clears properties");
  reset();
  command("luma");
  Check(running() && mode() == "luma" && env.starts == 1 && !env.redraws, "direct luma from closed");
  env.full = false;
  d.FrameMove();
  d.Finish();
  Check(off() && env.stops == 1, "leaving fullscreen stops measurement");
  reset();
  env.enabled = false;
  d.Open();
  Check(off() && !env.starts, "direct window open rechecks the setting");
  reset();
  // (3.0) A phone can look at it too, with the dialog or without it: one engine, let go with the last of them.
  reset();
  OpenAfar();
  OpenAfar();
  Check(Get().open && g_active && IsOpenAfar() && env.starts == 1 && !d.m_active, "a phone opens it without the dialog");
  command("rgb");
  Check(running() && env.starts == 1 && env.redraws >= 1 && Mode() == WaveMode::RGB,
        "the dialog joins what a phone has open, in its own view");
  d.Close(true);
  Check(Get().open && g_active && !env.stops, "the dialog closed, a phone still looks");
  CloseAfar();
  CloseAfar();
  Check(off() && !IsOpenAfar() && env.stops == 1, "the last one lets go of it, once");
  reset();
  command("parade");
  OpenAfar();
  Check(running() && Mode() == WaveMode::PARADE && env.starts == 1, "a phone does not change the view of the dialog");
  CloseAfar();
  Check(running() && !env.stops, "a phone that leaves does not close the dialog");
  reset();
  // (3.0) The button of the player information: for this time, whatever the setting says.
  for (auto& info : playerInformation)
  {
    const std::string whose = &info == playerInformation ? " (Estuary)" : " (another skin)";
    const auto check = [&](bool cond, const char* label) { Check(cond, (label + whose).c_str()); };
    info = {};
    info.m_active = true;
    env.enabled = false;
    command("panel");
    check(running() && mode() == "luma" && env.starts == 1 && info.m_closing,
          "the button opens it with the setting off, and the player information closes");
    d.FrameMove();
    check(running() && d.CanBeActivated(), "asked by its button, it stays");
    cycle();
    cycle();
    check(running() && Mode() == WaveMode::PARADE, "asked by its button, it has its views");
    cycle();
    d.Finish();
    cycle();
    command("rgb");
    check(off() && !d.CanBeActivated() && env.opens == 1 && env.stops == 1, "closed, the setting counts again");
    info = {};
    reset();
  }
  env.enabled = false;
  command("panel");
  env.full = false;
  d.FrameMove();
  d.Finish();
  env.full = true;
  cycle();
  Check(off() && env.opens == 1 && env.stops == 1, "a video that ends lets go of what the button asked");
  using Missing = std::pair<bool Environment::*, const char*>;
  for (const auto& [what, label] : {Missing{&Environment::video, "the button without a video leaves nothing behind"},
                                    {&Environment::full, "the button away from the video leaves nothing behind"},
                                    {&Environment::setting, "the button without the setting leaves nothing behind"},
                                    {&Environment::loaded, "the button without the layout leaves nothing behind"}})
  {
    reset();
    env.enabled = false;
    env.*what = false;
    command("panel");
    env.*what = true;
    cycle();
    Check(off() && !env.starts, label);
  }
  reset();
  command("rgb");
  command("panel");
  Check(running() && Mode() == WaveMode::RGB && env.opens == 1 && env.starts == 1 && !env.redraws,
        "the button keeps what is open");
  reset();
  std::printf("SCOPEACTIONS %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
