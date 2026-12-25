/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// Real built-in dispatch, dialog control, fullscreen back actions and service
// lifetime. Stand-ins for the window system, the player, rendering and workers.
#include "input/actions/ActionIDs.h"
#include "input/keymaps/remote/IRRemoteIDs.h"
#include "utils/Geometry.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#define HAVE_DVBRIDGE 1

enum
{
  WINDOW_FULLSCREEN_VIDEO = 1, WINDOW_DIALOG_HADES_SCOPES,
  WINDOW_DIALOG_PLAYER_PROCESS_INFO, WINDOW_DIALOG_HADES_PLAYER_INFO, WINDOW_DIALOG_VIDEO_OSD, WINDOW_DIALOG_BUSY,
  WINDOW_DIALOG_BUSY_NOCANCEL, WINDOW_SETTINGS, WINDOW_LIST, WINDOW_ADDON
};
struct CAction
{
  int id;
  unsigned int button = 0;
  int GetID() const { return id; }
  int GetAmount(int) const { return 0; }
  unsigned int GetButtonCode() const { return button; }
};

struct Environment
{
  bool enabled = true, setting = true, window = true, gui = true, loaded = true;
  bool yes = false, locked = false; //!< what is answered to the question; the settings have a code that nobody gives
  int asks = 0, saves = 0;
  bool video = true, full = true, discMenu = false, modal = false, modalClosing = false;
  int previous = 0, osd = 0, opens = 0, closes = 0, starts = 0, stops = 0, redraws = 0;
  int writes = 0, deinit = 0, frames = 0;
  unsigned int now = 1000;
  int64_t at = 5000; //!< the place in the film, ms
  int wide = 1920; //!< the interface, in pixels
  float bar = 0.0f; //!< there is something at the bottom of the video
} env;
// (what the settings keep: it outlives a window)
int savedCorner = 2;
std::string savedLast = "light,normal,clear";

// what a window is made of
struct CGUIControl
{
  virtual ~CGUIControl() = default;
  bool visible = true;
  CRect region;
  bool IsVisible() const { return visible; }
  virtual bool IsGroup() const { return false; }
  const CRect& GetRenderRegion() const { return region; }
  void SetVisible(bool on) { visible = on; }
};
struct CGUIControlGroup : CGUIControl
{
  std::vector<CGUIControl*> children;
  bool IsGroup() const override { return true; }
  const std::vector<CGUIControl*>& Children() const { return children; }
};
struct OverTheVideo : CGUIControlGroup
{
  bool modal = true;
  bool IsModalDialog() const { return modal; }
};
std::map<int, OverTheVideo*> others; //!< the other windows that are open, by their number

class CGUIDialogHadesScopes;
struct CGUIDialog;
struct CHadesPanelActions { static void Analyser(); };
struct CVariant
{
  std::string text;
  explicit CVariant(const std::string& words) : text(words) {}
  explicit CVariant(int core) : text(std::to_string(core)) {}
};
struct CGUIUtils { static std::string GetHadesString(unsigned core, unsigned) { return std::to_string(core); } };
struct CGUIDialogYesNo
{
  static inline std::string said;
  static bool ShowAndGetInput(const CVariant& heading, const CVariant& text)
  {
    ++env.asks;
    said = heading.text + " " + text.text;
    return env.yes;
  }
};
struct Setting { int GetLevel() const { return 3; } } oneSetting;
struct Locks { bool CheckSettingLevelLock(int level, bool enforce) { return level == 3 && enforce && !env.locked; } } g_passwordManager;
struct CSettings
{
  static constexpr const char* SETTING_VIDEOPLAYER_HADESSCOPESLAST = "last";
  static constexpr const char* SETTING_VIDEOPLAYER_HADESSCOPESCORNER = "corner";
};
struct CApplicationPlayer
{
  bool IsPlayingVideo() const { return env.video; }
  bool IsInMenu() const { return env.discMenu; }
  int64_t GetTime() const { return env.at; }
};
struct Services
{
  template<class T> T* GetComponent() { static T p; return &p; }
  Services* GetSettings() { return this; }
  const Setting* GetSetting(const char*) const { return env.setting ? &oneSetting : nullptr; }
  bool GetBool(const char*) const { return env.enabled; }
  int GetInt(const std::string& id) const { return id == "corner" ? savedCorner : 0; }
  std::string GetString(const std::string& id) const { return id == "last" ? savedLast : std::string(); }
  void SetInt(const std::string& id, int value) { if (id == "corner") savedCorner = value; }
  void SetString(const std::string& id, const std::string& value) { if (id == "last") savedLast = value; }
  void SetBool(const char*, bool on) { env.enabled = on; }
  void Save() { ++env.saves; }
  Services& GetWindowManager() { return *this; }
  int GetActiveWindow() const { return env.full ? WINDOW_FULLSCREEN_VIDEO : 0; }
  template<class T> T* GetWindow(int id)
  {
    static T dialog;
    return env.window && id == WINDOW_DIALOG_HADES_SCOPES ? &dialog : nullptr;
  }
  CGUIDialog* GetDialog(int id);
  std::vector<int> GetActiveDialogs() const
  {
    std::vector<int> ids{WINDOW_DIALOG_HADES_SCOPES};
    for (const auto& [id, other] : others)
      ids.push_back(id);
    return ids;
  }
  const OverTheVideo* GetWindow(int id) const { return others.contains(id) ? others.at(id) : nullptr; }
  Services& GetGfxContext() { return *this; }
  int GetWidth() const { return env.wide; }
  int GetHeight() const { return env.wide * 9 / 16; }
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
Services* GetWinSystem() { return &services; }
} // namespace CServiceBroker

namespace HADES_SCOPES
{
enum class State { WAITING, MEASURED, NO_COMPUTE, OWN_PLANE, STOPPED };
struct Shown
{
  State state = State::WAITING;
  bool late = false;
  struct Signal { bool operator==(const Signal&) const = default; } output;
  struct Stats { bool valid = false; } outStats;
  uint64_t generation = 0;
} newest;
struct Drawer
{
  std::atomic<unsigned> m_for{0};
  void Redraw() { ++env.redraws; }
  void Start() { ++env.starts; }
  void Stop() { ++env.stops; }
};
struct Cadence {};
//! (3.0.1: that the analyser was used once is noted in a file)
constexpr const char* USED_FILE = "used";
struct Service
{
  std::atomic<bool> used{false};
  bool open = false, saidLate = false, failed = false;
  std::string why, contexts;
  int gpuSum = 0, withFrameSum = 0, cpuSum = 0, timed = 0, back = 0;
  int64_t passAt = 0;
  Cadence cadence;
  Drawer drawer;
};
Service& Get() { static Service s; return s; }
bool g_active = false;
void LetGo(Service&) { g_active = false; }
void Log(Service&, const char*) {}
void EndFrame(Service&) {}
bool Take(Shown& shown, uint64_t generation)
{
  if (newest.generation == generation)
    return false;
  shown = newest;
  return true;
}
const int LOGINFO = 0;
struct CLog { template <typename... Args> static void Log(int, const char*, Args...) {} };
} // namespace HADES_SCOPES
namespace XFILE
{
struct CFile
{
  static bool Exists(const std::string&) { return false; }
  bool OpenForWrite(const std::string&, bool) { return true; }
  void Close() {}
};
} // namespace XFILE
using namespace HADES_SCOPES;

Services* Settings() { return &services; }
CApplicationPlayer* Player() { return services.GetComponent<CApplicationPlayer>(); }
unsigned int Now() { return env.now; }
namespace StringUtils
{
std::string Said(const std::string& s) { return s; }
std::string Said(const char* s) { return s; }
std::string Said(int n) { return std::to_string(n); }
std::string Format(std::string text, auto... args)
{
  for (const std::string& arg : {Said(args)...})
    text.replace(text.find("{}"), 2, arg);
  return text;
}
std::vector<std::string> Split(const std::string& text, char at)
{
  std::vector<std::string> parts;
  std::istringstream in(text);
  for (std::string part; std::getline(in, part, at);)
    parts.push_back(part);
  return parts;
}
} // namespace StringUtils
std::string Text(uint32_t id) { return std::to_string(id); }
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
CGUIDialog infoDialogs[2];
CGUIDialog* Services::GetDialog(int id)
{
  return id == WINDOW_DIALOG_PLAYER_PROCESS_INFO ? &infoDialogs[0]
         : id == WINDOW_DIALOG_HADES_PLAYER_INFO ? &infoDialogs[1]
                                                 : nullptr;
}
class CGUIDialogHadesScopes : public CGUIDialog
{
public:
#include <scopedecl.inc>
  bool CanBeActivated() const;
  static constexpr const char* SETTING = "videoplayer.hadesscopes";
  struct Picture { struct { void reset() {} } texture; } m_film, m_display, m_moved, m_stay, m_wave, m_cells, m_frame,
      m_filmPeak, m_displayPeak, m_average, m_marks, m_arrow, m_dot;
  std::pair<int, int> m_frameSize;
  uint64_t m_wholeSerial = 0;
  Shown m_shown;
  std::map<std::string, std::string> props;
  struct Value
  {
    std::string text;
    const std::string& asString() const { return text; }
  };
  Value GetProperty(const std::string& key) { return {props[key]}; }
  void SetProperty(const std::string& key, const std::string& value)
  {
    ++env.writes;
    props[key] = value;
  }
  std::map<int, CGUIControl> controls;
  CGUIControl* GetControl(int id) { return &controls[id]; }
  CRect m_video{0.0f, 138.0f, 1920.0f, 942.0f};
  int words = 0;
  void WordsBelow() { ++words; }
  void Take(const Shown& shown) { m_shown = shown; }
  void Words();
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

std::array<float, 4> CGUIDialogHadesScopes::Around() const { return {env.bar, 0.0f, 138.0f, 942.0f}; }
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
  using View = CGUIDialogHadesScopes::View;
  using Size = CGUIDialogHadesScopes::Size;
  CGUIWindowFullScreen full;
  auto action = [&](int id) { return full.OnAction(CAction{id}); };
  auto reset = [&]() {
    if (d.m_active)
      d.Close(true);
    env = {};
    newest = {};
    others.clear();
    savedCorner = 2;
    savedLast = "light,normal,clear";
  };
  auto toggle = [] { Command("hadesscopes"); };
  auto command = [](const char* suffix) { Command(std::string("hadesscopes") + suffix); };
  auto running = [&] { return d.m_active && !d.m_closing && Get().open && g_active; };
  auto off = [&] { return !d.m_active && !Get().open && !g_active; };
  auto view = [&]() { return d.props["hades.scopes.view"]; };
  auto size = [&]() { return d.props["hades.scopes.size"]; };
  auto mode = [&]() { return d.props["hades.scopes.mode"]; };
  auto state = [&]() { return d.props["hades.scopes.measurement"]; };

  env.enabled = false;
  toggle();
  Check(off() && !d.CanBeActivated() && !env.starts, "disabled by default");
  reset();
  Check(action(ACTION_NAV_BACK) && env.previous == 1 && off(), "back without analyzer");
  toggle();
  Check(running() && d.m_view == View::LIGHT && d.m_size == Size::NORMAL && view() == "light" && size() == "normal" &&
            env.starts == 1,
        "the key opens it on the light");
  toggle();
  Check(d.m_closing && env.closes == 1 && !env.stops, "the key starts an animated close");
  toggle();
  Check(running() && env.starts == 1, "the key reopens during fade");
  reset();
  auto back = [&](int key) {
    reset();
    toggle();
    const bool taken = action(key);
    return taken && env.previous == 0 && d.m_closing && env.closes == 1;
  };
  Check(back(ACTION_NAV_BACK), "back dismisses without leaving video");
  Check(back(ACTION_PREVIOUS_MENU), "previous menu dismisses without leaving video");
  Check(back(ACTION_SHOW_GUI), "escape dismisses without leaving video");
  Check(action(ACTION_SHOW_GUI) && !env.previous && env.closes == 1, "repeat during fade stays in video");
  Check(!action(ACTION_STEP_FORWARD) && !action(ACTION_SELECT_ITEM), "a window that is closing takes no key");
  d.Finish();
  Check(off() && env.stops == 1 && action(ACTION_NAV_BACK) && env.previous == 1, "next back works after fade");
  reset();
  toggle();
  env.discMenu = true;
  Check(!action(ACTION_STEP_FORWARD) && !action(ACTION_MOVE_UP) && !action(ACTION_SELECT_ITEM) &&
            action(ACTION_NAV_BACK) && env.previous == 1 && running(),
        "disc navigation unchanged");
  env.discMenu = false;
  env.modal = true;
  Check(!action(ACTION_STEP_FORWARD) && action(ACTION_SHOW_GUI) && env.previous == 2 && running(),
        "modal fallthrough unchanged");
  env.modalClosing = true;
  Check(action(ACTION_NAV_BACK) && env.previous == 3 && running(), "closing modal retains back");
  env.modal = env.modalClosing = false;
  Check(!action(ACTION_PAUSE) && !action(ACTION_STOP) && !action(ACTION_PLAYER_FORWARD) && !action(ACTION_NEXT_ITEM) &&
            view() == "light" && running(),
        "other playback controls stay with the video");
  Check(full.OnAction(CAction{ACTION_SHOW_OSD, static_cast<unsigned int>('M')}) &&
            full.OnAction(CAction{ACTION_SHOW_OSD, XINPUT_IR_REMOTE_MENU}) && action(ACTION_TRIGGER_OSD) && env.osd == 3 &&
            !d.m_paint && running(),
        "the key of the menu opens the bar of the video");
  env.video = false;
  d.FrameMove();
  d.Finish();
  Check(off() && env.stops == 1, "playback end closes overlay");
  reset();
  env.loaded = false;
  toggle();
  Check(off() && env.starts == 0, "missing layout does not start worker");

  // ---- the keys that it takes from the video while it is open
  reset();
  Check(!action(ACTION_STEP_FORWARD) && !action(ACTION_STEP_BACK) && !action(ACTION_BIG_STEP_FORWARD) &&
            !action(ACTION_SELECT_ITEM) && action(ACTION_SHOW_OSD) && env.osd == 1,
        "closed, every key is the video's");
  toggle();
  std::string seen;
  for (int i = 0; i < 6; ++i)
  {
    Check(action(i % 2 ? ACTION_MOVE_RIGHT : ACTION_STEP_FORWARD), "right: the next view");
    seen += view() + (view() == "wave" ? "/" + mode() : "") + " ";
  }
  Check(seen == "wave/rgb wave/apart colours film all light ", "right goes round the views");
  seen.clear();
  for (int i = 0; i < 6; ++i)
  {
    Check(action(i % 2 ? ACTION_MOVE_LEFT : ACTION_STEP_BACK), "left: the view before");
    seen += view() + (view() == "wave" ? "/" + mode() : "") + " ";
  }
  Check(seen == "all film colours wave/apart wave/rgb light ", "left goes round them the other way");
  Check(action(ACTION_BIG_STEP_FORWARD) && size() == "large" && action(ACTION_MOVE_UP) && size() == "large",
        "up: larger, up to the largest");
  Check(action(ACTION_BIG_STEP_BACK) && size() == "normal" && action(ACTION_CHAPTER_OR_SCENE_OR_BIG_STEP_BACK) &&
            size() == "small" && d.m_corner == 2,
        "down: smaller, down to the corner");
  seen.clear();
  for (int i = 0; i < 4; ++i)
  {
    Check(action(ACTION_CHAPTER_OR_BIG_STEP_BACK), "down in the corner: the next corner");
    seen += std::to_string(d.m_corner);
  }
  Check(seen == "4312" && size() == "small", "round the four corners");
  Check(!action(ACTION_STEP_FORWARD) && !action(ACTION_STEP_BACK) && !action(ACTION_SELECT_ITEM) &&
            action(ACTION_SHOW_OSD) && env.osd == 2 && view() == "light",
        "small, left, right and OK stay with the video");
  Check(action(ACTION_MOVE_UP) && size() == "normal", "up: out of the corner");
  Check(action(ACTION_SHOW_OSD) && d.m_paint && env.osd == 2 && action(ACTION_SELECT_ITEM) && !d.m_paint,
        "OK paints where the picture is at a limit, and stops");
  command("all");
  Check(view() == "all" && action(ACTION_MOVE_UP) && size() == "normal" && action(ACTION_MOVE_DOWN) && size() == "small" &&
            action(ACTION_MOVE_UP) && size() == "normal",
        "all of it at once has one size, besides the corner");

  // ---- as it was the last time
  reset();
  toggle();
  action(ACTION_STEP_BACK);
  action(ACTION_STEP_BACK);
  action(ACTION_BIG_STEP_FORWARD);
  action(ACTION_SELECT_ITEM);
  d.Close(true);
  Check(off() && savedLast == "film,large,paint" && view().empty() && state().empty(), "what it was is kept, and its words let go");
  d.m_view = View::LIGHT;
  d.m_size = Size::NORMAL;
  d.m_paint = false;
  toggle();
  Check(running() && view() == "film" && size() == "large" && d.m_paint, "it opens as it was the last time");
  d.Close(true);
  savedLast = "nothing,like,this,at all";
  savedCorner = 9;
  toggle();
  Check(running() && view() == "film" && d.m_corner == 4, "a setting that is damaged changes nothing of it");
  d.Close(true);
  savedLast = "none,huge,paint";
  toggle();
  Check(running() && view() == "film" && size() == "large", "a view that is not known neither");

  // ---- the commands
  reset();
  auto attempt = [&]() {
    for (const char* key : {"", "open", "light", "colours", "film", "all", "luma", "rgb", "parade", "close"})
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
  Check(running() && env.starts == 1 && view() == "light" && state() == "waiting", "open publishes its view before measurements");
  int before = env.writes;
  command("open");
  command("light");
  Check(env.opens == 1 && env.starts == 1 && !env.redraws && env.writes == before, "open and same view have no extra work");
  for (const auto& [name, shows, how] : {std::array{"rgb", "wave", "rgb"}, {"luma", "wave", "luma"}, {"parade", "wave", "apart"},
                                         {"colours", "colours", "rgb"}, {"film", "film", "rgb"}, {"all", "all", "rgb"}})
  {
    command(name);
    Check(view() == shows && mode() == how && env.opens == 1, "a command goes to its view");
  }
  command("rgb");
  command("open");
  Check(view() == "wave" && mode() == "rgb" && env.opens == 1, "open preserves the view");
  // what is measured, for the words and for a skin
  const auto measure = [&](State now, bool valid, bool late) {
    newest.state = now;
    newest.outStats.valid = valid;
    newest.late = late;
    ++newest.generation;
    d.FrameMove();
  };
  measure(State::MEASURED, true, false);
  Check(state() == "measured", "a measurement is published");
  before = env.writes;
  int said = d.words;
  for (int i = 0; i < 32; ++i)
  {
    env.now += 10;
    measure(State::MEASURED, true, false);
  }
  Check(env.writes == before && d.words == said, "numbers that come faster than they can be read wait");
  env.now += 200;
  d.FrameMove();
  Check(d.words == said + 1 && env.writes == before, "and are said once, without another word for what is the same");
  measure(State::MEASURED, true, true);
  Check(state() == "late", "late measurements are identifiable, at once");
  measure(State::NO_COMPUTE, false, false);
  Check(state() == "no-compute", "missing compute can be reported");
  measure(State::OWN_PLANE, false, false);
  Check(state() == "separate-plane", "video on another plane has nothing measured");
  measure(State::STOPPED, false, false);
  Check(state() == "stopped", "cost stop differs from a closed dialog");
  measure(State::MEASURED, false, false);
  Check(state() == "waiting", "a pass without a picture is not a measurement");
  env.modal = true;
  command("close");
  command("close");
  Check(d.m_closing && env.closes == 1 && !env.stops && env.starts == 1, "explicit close is idempotent");
  command("colours");
  Check(running() && view() == "colours" && env.starts == 1, "reopen during close goes to its view without another worker");
  command("close");
  d.Finish();
  command("close");
  Check(off() && env.stops == 1 && view().empty() && state().empty() && env.closes == 2,
        "close clears both properties and stops once");
  reset();
  command("parade");
  Check(running() && view() == "wave" && mode() == "apart" && env.redraws == 0, "a view from closed starts there");
  env.enabled = false;
  command("luma");
  Check(mode() == "apart", "disabled command cannot change the view");
  d.FrameMove();
  d.Finish();
  Check(off() && view().empty() && state().empty(), "disabling setting clears properties");
  reset();
  toggle();
  env.full = false;
  d.FrameMove();
  d.Finish();
  Check(off() && env.stops == 1, "leaving fullscreen stops measurement");
  reset();
  env.enabled = false;
  d.Open();
  Check(off() && !env.starts, "direct window open rechecks the setting");

  // (3.0) The place in the film goes on while nothing is measured: its graph is arranged again each second, and only its.
  reset();
  command("film");
  d.FrameMove();
  const auto arranged = [&](int64_t at)
  {
    d.m_arranged = true;
    d.m_changed = false;
    env.at = at;
    d.FrameMove();
    return !d.m_arranged && d.m_changed;
  };
  Check(running() && view() == "film" && !arranged(5400) && arranged(6000) && !arranged(6999) && arranged(3000),
        "the place in the film moves with it, once a second");
  command("light");
  d.FrameMove();
  Check(view() == "light" && !arranged(9000), "a view without the film is not arranged for its place");

  // (3.0) A phone can look at it too, with the dialog or without it: one engine, let go with the last of them.
  reset();
  OpenAfar();
  OpenAfar();
  Check(Get().open && g_active && IsOpenAfar() && env.starts == 1 && !d.m_active, "a phone opens it without the dialog");
  command("rgb");
  Check(running() && env.starts == 1 && env.redraws >= 1 && view() == "wave",
        "the dialog joins what a phone has open, in its own view");
  d.Close(true);
  Check(Get().open && g_active && !env.stops, "the dialog closed, a phone still looks");
  CloseAfar();
  CloseAfar();
  Check(off() && !IsOpenAfar() && env.stops == 1, "the last one lets go of it, once");
  reset();
  command("colours");
  OpenAfar();
  Check(running() && view() == "colours" && env.starts == 1, "a phone does not change the view of the dialog");
  CloseAfar();
  Check(running() && !env.stops, "a phone that leaves does not close the dialog");

  // (3.0) With its setting off, as it comes, the key and each button ask once whether to turn it on.
  for (const bool key : {true, false})
  {
    const std::string who = key ? " (the key)" : " (the button)";
    const auto check = [&](bool cond, const char* label) { Check(cond, (label + who).c_str()); };
    const auto ask = [&] { key ? toggle() : command("panel"); };
    reset();
    env.enabled = false;
    ask();
    check(off() && env.asks == 1 && CGUIDialogYesNo::said == "60750 67441" && !env.enabled && !env.saves && !env.starts,
          "off, it asks, and a no leaves everything as it was");
    env.yes = true;
    ask();
    check(running() && env.asks == 2 && env.enabled && env.saves == 1 && view() == "light", "a yes turns it on and opens it");
    toggle();
    d.Finish();
    ask();
    check(running() && env.asks == 2 && env.enabled, "on, nothing is asked again");
    reset();
    env.enabled = env.full = false;
    env.yes = true;
    ask();
    check(off() && !env.asks && !env.enabled, "away from the video it asks nothing");
  }

  // (3.0) The settings with a code that is not given: it is open for this time, and the setting stays off.
  reset();
  for (auto& info : infoDialogs)
  {
    const std::string whose = &info == infoDialogs ? " (Estuary)" : " (another skin)";
    const auto check = [&](bool cond, const char* label) { Check(cond, (label + whose).c_str()); };
    info = {};
    info.m_active = true;
    env.enabled = false;
    env.yes = env.locked = true;
    command("panel");
    check(running() && view() == "light" && env.starts == 1 && info.m_closing,
          "the button opens it with the setting off, and the player information closes");
    check(!env.enabled && !env.saves, "without the code the setting stays off");
    env.yes = false;
    d.FrameMove();
    check(running() && d.CanBeActivated(), "asked by its button, it stays");
    check(action(ACTION_STEP_FORWARD) && view() == "wave" && running(), "asked by its button, it has its views");
    toggle();
    d.Finish();
    toggle();
    command("rgb");
    check(off() && !d.CanBeActivated() && env.opens == 1 && env.stops == 1, "closed, the setting counts again");
    info = {};
    reset();
  }
  env.enabled = false;
  env.yes = env.locked = true;
  command("panel");
  env.yes = env.full = false;
  d.FrameMove();
  d.Finish();
  env.full = true;
  command("light");
  toggle();
  Check(off() && env.opens == 1 && env.stops == 1, "a video that ends lets go of what the button asked");
  using Missing = std::pair<bool Environment::*, const char*>;
  for (const auto& [what, label] : {Missing{&Environment::video, "the button without a video leaves nothing behind"},
                                    {&Environment::full, "the button away from the video leaves nothing behind"},
                                    {&Environment::setting, "the button without the setting leaves nothing behind"},
                                    {&Environment::loaded, "the button without the layout leaves nothing behind"}})
  {
    reset();
    env.enabled = false;
    env.yes = env.locked = true;
    env.*what = false;
    command("panel");
    CGUIDialogHadesScopes::Ask();
    env.*what = true;
    env.yes = false;
    command("light");
    toggle();
    Check(off() && !env.starts, label);
  }
  reset();
  command("rgb");
  command("panel");
  Check(running() && view() == "wave" && env.opens == 1 && env.starts == 1 && !env.redraws, "the button keeps what is open");
  // (3.0) Another window over the video: it goes on where there is room, or waits for it to close.
  reset();
  CGUIControl shade, closer, panel, scrolled;
  CGUIControlGroup inside;
  OverTheVideo window;
  shade.region = CRect(-2000.0f, -2000.0f, 4000.0f, 4000.0f); // (what darkens the screen, and the button that closes)
  closer.region = CRect(0.0f, 0.0f, 1920.0f, 1080.0f);
  inside.region = shade.region;
  inside.children = {&closer, &panel, &scrolled};
  window.children = {&shade, &inside};
  window.region = shade.region;
  scrolled.visible = false;
  scrolled.region = CRect(0.0f, 0.0f, 1900.0f, 1000.0f);
  const auto over = [&](const CRect& where, int id)
  {
    others.clear();
    panel.region = where;
    if (id)
      others[id] = &window;
    d.FrameMove();
  };
  const CRect right(770.0f, 93.0f, 1824.0f, 991.0f), middle(300.0f, 60.0f, 1620.0f, 1020.0f), none;
  const auto drawn = [&] { return d.controls[900].visible && d.controls[950].visible && d.controls[960].visible; };
  const auto hidden = [&] { return !d.controls[900].visible && !d.controls[950].visible && !d.controls[960].visible; };
  toggle();
  d.FrameMove();
  Check(running() && size() == "normal" && drawn() && d.Corner() == 2, "alone over the video it is as it was chosen");
  over(right, WINDOW_SETTINGS);
  Check(size() == "small" && d.Corner() == 1 && drawn(), "beside the settings it goes on small, in the corner that is free");
  Check(d.m_size == Size::NORMAL && d.m_corner == 2 && running(), "what was chosen stays while it makes way");
  over(none, 0);
  Check(size() == "normal" && d.Corner() == 2 && drawn(), "and it is back as it was once they close");
  over(CRect(96.0f, 93.0f, 1150.0f, 991.0f), WINDOW_ADDON);
  Check(size() == "small" && d.Corner() == 2 && drawn(), "the corner that was chosen is the first that is tried");
  over(middle, WINDOW_LIST);
  Check(hidden() && running() && !env.stops, "under a window that leaves no corner it is not drawn, and goes on");
  over(none, 0);
  Check(size() == "normal" && drawn(), "and it is drawn again");
  over(CRect(700.0f, 60.0f, 1220.0f, 300.0f), WINDOW_LIST);
  Check(size() == "normal" && drawn(), "a window that does not touch it leaves it where it is");
  env.wide = 3840;
  shade.region = CRect(-4000.0f, -4000.0f, 8000.0f, 8000.0f);
  closer.region = CRect(0.0f, 0.0f, 3840.0f, 2160.0f);
  over(CRect(192.0f, 186.0f, 2300.0f, 1982.0f), WINDOW_SETTINGS);
  Check(size() == "small" && d.Corner() == 2 && drawn(), "on an interface of 4K too");
  env.wide = 1920;
  closer.region = CRect(0.0f, 0.0f, 1920.0f, 1080.0f);
  window.modal = false;
  d.m_paint = true;
  for (const int id : {WINDOW_DIALOG_PLAYER_PROCESS_INFO, WINDOW_DIALOG_HADES_PLAYER_INFO})
  {
    const std::string whose = id == WINDOW_DIALOG_PLAYER_PROCESS_INFO ? " (Estuary)" : " (another skin)";
    over(none, id);
    Check(hidden() && !d.Paints() && running(), ("under the player information it is not drawn, nor paints the picture" + whose).c_str());
    over(none, 0);
    Check(drawn() && d.Paints() && size() == "normal", ("and it is back once that closes" + whose).c_str());
  }
  d.m_paint = false;
  window.modal = true;
  for (const int id : {WINDOW_DIALOG_VIDEO_OSD, WINDOW_DIALOG_BUSY, WINDOW_DIALOG_BUSY_NOCANCEL})
  {
    over(middle, id);
    Check(drawn() && size() == "normal", ("the bar of the video and what turns while one waits do not move it (" + std::to_string(id - WINDOW_DIALOG_VIDEO_OSD) + ")").c_str());
  }
  over(right, WINDOW_SETTINGS);
  command("close");
  d.Finish();
  over(none, 0);
  toggle();
  Check(size() == "normal" && savedLast == "light,normal,clear" && savedCorner == 2, "closed beside the settings, it opens as it was chosen");
  over(right, WINDOW_SETTINGS);
  command("close");
  d.Finish();
  toggle();
  Check(size() == "small" && d.Corner() == 1 && drawn(), "opened beside the settings, it has its corner from the start");
  reset();
  std::printf("SCOPEACTIONS %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
