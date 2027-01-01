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
#include <memory>
#include <numbers>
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
  bool paused = false;
  int raised = 0; //!< the voices, by a decibel
  int tracks = 1; //!< of sound, that the video has
  bool plays = true; //!< ... and one of them can be played
  int changed = 0; //!< a setting, as the remedy says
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
// (3.1) the sound: what HadesSound.h, its room and the remedies say, as the test has it
namespace AE::SOUND
{
constexpr float SILENT_DB = -200.0f;
constexpr size_t MOST_SPEAKERS = 2;
} // namespace AE::SOUND
namespace KODI::UTILS::REMEDY { enum class Kind { NONE, SETTING }; }
namespace HADES_SOUND
{
enum class From { NOTHING, OUTPUT, COPY };
enum class Told { NOTHING, COVERED, CLEAR };
using Levels = std::array<float, 2>;
struct Reading
{
  double at = 0.0;
  Levels level{};
};
struct Shown
{
  From from = From::NOTHING;
  int why = 0;
  Reading now;
  std::vector<int> speakers;
  bool headphones = false;
  struct Carried
  {
    std::vector<int> speakers;
    Reading now;
  };
  Carried carried = {};
} heard; //!< what is heard now
Told told = Told::CLEAR; //!< ... and what is to be said of it
double clock = 100.0;
bool mixes = true; //!< Kodi has the voices in its hands
Shown Take() { return heard; }
Told Tell(const Shown&) { return told; }
double Clock() { return clock; }
struct Sentence { Told Next(Told now, double) { return now; } };
std::string_view WhyNothing(int, int tracks, bool plays, bool paused)
{
  return !tracks ? "none" : !plays ? "unplayed" : paused ? "paused" : "waiting";
}
bool RaiseVoices()
{
  env.raised += mixes;
  return mixes;
}
} // namespace HADES_SOUND
struct Remedy
{
  KODI::UTILS::REMEDY::Kind kind;
  std::string setting;
} theRemedy{};
struct CHadesPanelActions
{
  static void Analyser();
  static Remedy SoundRemedy(const HADES_SOUND::Shown&) { return theRemedy; }
  static void ChangeSetting(const std::string&) { ++env.changed; }
};
struct CGUIHadesRoomControl
{
  static constexpr float YAW = -0.55f, PITCH = 0.6f;
  std::vector<int> seats{0, 1, 2};
  std::optional<size_t> chosen;
  float yaw = YAW, pitch = PITCH;
  const std::vector<int>& Seats() const { return seats; }
  std::optional<size_t> Chosen() const { return chosen; }
  void Choose(std::optional<size_t> seat) { chosen = seat; }
  float Yaw() const { return yaw; }
  float Pitch() const { return pitch; }
  void Turn(float aside, float down, float) { yaw = aside, pitch = down; }
};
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
  bool IsPausedPlayback() const { return env.paused; }
  bool IsPlaying() const { return env.video; }
  int GetAudioStreamCount() const { return env.tracks; }
  bool HasAudio() const { return env.tracks > 0 && env.plays; }
  bool IsInMenu() const { return env.discMenu; }
  int64_t GetTime() const { return env.at; }
  int64_t GetTotalTime() const { return 123000; }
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
struct Scale { bool percent = false; double topNits = 1000.0; };
struct Shown
{
  State state = State::WAITING;
  bool late = false;
  struct Signal { bool hdr = false; bool operator==(const Signal&) const = default; } input, output;
  struct Stats { bool valid = false; } inStats, outStats;
  Scale scale;
  bool hasInput = false, displayMaps = false, lowLatency = false;
  double limitNits = 0.0;
  unsigned int measuredVideo = 0;
  double measuredSeconds = -1.0;
  uint64_t generation = 0;
} newest;
unsigned int videoNumber = 1;
unsigned int VideoNow() { return videoNumber; }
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
enum { TIME_FORMAT_H_MM_SS, TIME_FORMAT_MM_SS };
namespace StringUtils
{
std::string Said(const std::string& s) { return s; }
std::string Said(const char* s) { return s; }
std::string Said(int n) { return std::to_string(n); }
std::string Format(std::string text, auto... args)
{
  // (a text of the interface is its number here, and has no place for them)
  for (const std::string& arg : {Said(args)...})
    if (const size_t at = text.find("{}"); at != std::string::npos)
      text.replace(at, 2, arg);
    else
      text += " " + arg;
  return text;
}
std::string SecondsToTimeString(long seconds, int form)
{
  return std::to_string(form) + ":" + std::to_string(seconds);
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
  struct Picture { int clears = 0; void Drop() { ++clears; } } m_film, m_display, m_moved, m_stay, m_wave, m_cells, m_frame,
      m_filmPeak, m_displayPeak, m_average, m_marks, m_arrow, m_dot, m_disc, m_glow, m_heard;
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
  uint64_t wordsGeneration = 0;
  void WordsBelow() { ++words; wordsGeneration = m_shown.generation; }
  void Take(const Shown& shown) { m_shown = shown; }
  // (the sound: GUIDialogHadesScopesSound.cpp, its keys and its readings; what it draws is seen on the screen)
  using From = HADES_SOUND::From;
  using Told = HADES_SOUND::Told;
  int soundWords = 0, bars = 0;
  CGUIHadesRoomControl theRoom;
  bool hasRoom = true;
  CGUIHadesRoomControl* RoomNow() { return hasRoom ? &theRoom : nullptr; }
  CGUIHadesRoomControl* RoomAt(int) { return RoomNow(); }
  void SoundOpen(bool on)
  {
    if (std::exchange(m_soundOpen, on) != on)
      m_sound = {};
  }
  void SoundMove();
  void SoundStill() {}
  void SoundBars() { ++bars; }
  void SoundWords() { ++soundWords; }
  bool SoundHold();
  std::string_view SoundNothing(const HADES_SOUND::Shown& shown) const;
  void SoundGoesOn();
  bool SoundKey(const CAction& action);
  void SoundOk();
  void SoundRoom(bool in);
  std::unique_ptr<int> m_still;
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
using HADES_SOUND::From;
using HADES_SOUND::Levels;
using HADES_SOUND::Told;
struct CGUIWindow
{
  bool OnAction(const CAction&);
  bool OnBack(int);
};
// The card of the next episode and what is said of a paused video: neither is there while the analyser is
struct CGUIDialogHadesNext { static bool OnPlayerAction(const CAction&) { return false; } };
struct CGUIDialogHadesPause { static bool OnPlayerAction(const CAction&) { return false; } };
struct CGUIWindowFullScreen : CGUIWindow
{
  bool OnAction(const CAction&);
  //! What Back does to the film, when the user asks for that (VideoBack.h): not while the analyser is there
  bool Back(const CAction& what)
  {
    if (!stops || what.GetID() != ACTION_NAV_BACK)
      return false;
    ++stopped;
    return true;
  }
  bool stops = false;
  int stopped = 0;
  void ToggleOSD() { ++env.osd; }
  void TriggerOSD() { ++env.osd; }
};

CGUIDialogHadesScopes::Canvas CGUIDialogHadesScopes::CanvasOf() const
{
  const float width = static_cast<float>(services.GetWidth());
  const float height = static_cast<float>(services.GetHeight());
  return {{0.0f, 0.0f, width, height}, height, 0.0f, height};
}
CGUIDialogHadesScopes::Area CGUIDialogHadesScopes::Around() const
{
  return {env.bar > 0.0f, 0.0f, 1080.0f, 138.0f, 942.0f};
}
// The projector already masks 140 rows on each side of a 2.40 screen. What
// remains depends on its anchor and on the actual picture inside that screen.
namespace
{
using Canvas = CGUIDialogHadesScopes::Canvas;
constexpr Canvas CENTRED{{249, 140, 1671, 940}, 1080, 140, 940, true};
constexpr Canvas TOP{{249, 0, 1671, 800}, 1080, 0, 800, true};
constexpr Canvas BOTTOM{{249, 280, 1671, 1080}, 1080, 280, 1080, true};
constexpr CRect FILM{0, 180, 1920, 900};
using Area = CGUIDialogHadesScopes::Area;
static_assert(CENTRED.Rows(FILM, 140, true) == Area{true, 0, 1080, 54, 1026});
static_assert(CENTRED.Rows(FILM, 140, false).bottom == 1080);
static_assert(TOP.Rows({}, 140, true).top == 189 && TOP.Rows({}, 140, false).bottom == 1080);
static_assert(BOTTOM.Rows({}, 140, true).top == 0 && BOTTOM.Rows({}, 140, false).bottom == 891);
constexpr Area NARROW{true, 252, 828, 252, 828};
constexpr Area WARNING = NARROW.ForPlate(580, true);
static_assert(NARROW.ForPlate(580, false) == NARROW);
static_assert(WARNING.scale == 576.0f / 598.0f && Area::INNER + WARNING.extra == 48.0f);
static_assert(WARNING.Plate(580, 48, 48, 1824).Height() >= 598.0f);
static_assert(Area{false, 567, 1080, 567, 1080}.ForPlate(580, true).scale == 513.0f / 598.0f);
static_assert(Area{true, 0, 652, 0, 652}.ForPlate(580, true).extra == 0.0f);
constexpr auto PLATE_FIT = NARROW.Plate(580, 48, 48, 1824);
static_assert(NARROW.Together(580) && PLATE_FIT.y1 == 252 && PLATE_FIT.y2 == 828);
static_assert(Area::CONTENT - PLATE_FIT.Height() == 20 && Area::INNER == 26);
static_assert(!NARROW.Together(400) && NARROW.Plate(400, 48, 48, 1824).y1 == 300);
// A top plate starts below 210 on this 2.40 screen. Its midpoint crosses
// 540, but a separate message still belongs below the plate.
constexpr Area ANCHORED = TOP.Rows({}, 156, true);
constexpr auto HIGH_PLATE = ANCHORED.Plate(580, 48, 48, 1824);
static_assert(HIGH_PLATE.y1 > 258 && HIGH_PLATE.y2 < 839);
static_assert(ANCHORED.Status(HIGH_PLATE.y1, HIGH_PLATE.Height(), false) == HIGH_PLATE.y2 + 14);
constexpr Area LOW = BOTTOM.Rows({}, 156, false);
constexpr auto LOW_PLATE = LOW.Plate(580, 48, 48, 1824);
static_assert(LOW.Status(LOW_PLATE.y1, LOW_PLATE.Height(), false) == LOW_PLATE.y1 - 72);
static_assert(LOW.Status(LOW_PLATE.y1, LOW_PLATE.Height(), true) == 32);
constexpr Area CUSTOM = Area{true, 567, 1080, 567, 1080}.Fit(Area::MINIMUM);
constexpr auto VISIBLE = CUSTOM.Seen(CUSTOM.Plate(580, 48, 48, 1824));
static_assert(CUSTOM.scale == 513.0f / 576.0f && VISIBLE.y1 == 567 && VISIBLE.y2 == 1080);
static_assert(NARROW.Fit(Area::MINIMUM).scale == 1 && ANCHORED.Fit(Area::MINIMUM).scale == 1);
static_assert(Canvas::Across(100, 104, 1824) == 1);
constexpr float ACROSS = Canvas::Across(100, 110, 1824);
static_assert(ACROSS > 0.956f && ACROSS < 0.958f);
constexpr Area ZOOMED = Area{true, 0, 1080, 0, 1080, 1, ACROSS}.Fit(Area::MINIMUM);
static_assert(ZOOMED.scale == ACROSS && ZOOMED.bottom - ZOOMED.top > 1080);
static_assert(Area{true, 567, 1080, 567, 1080, 1, ACROSS}.Fit(Area::MINIMUM).scale == CUSTOM.scale);
} // namespace
#include <scopeactions.inc>

static int failures = 0;
void Check(bool cond, const char* label)
{
  std::printf("%s: %s\n", cond ? "ok" : "FAIL", label);
  if (!cond)
    ++failures;
}

// (3.1) The view of the sound, from where the film plays, a reading of it was taken and OK has raised the voices once: what
// the keys do with its room, and the readings that are held
template<class Act>
void Sound(Act&& action)
{
  auto& d = *services.GetWindow<CGUIDialogHadesScopes>(WINDOW_DIALOG_HADES_SCOPES);
  auto& now = HADES_SOUND::heard;
  auto& room = d.theRoom;
  const auto hear = [&](double at, float level)
  {
    now.now = {at, {level, level}};
    d.FrameMove();
  };
  // what OK is for, while it plays
  theRemedy = {KODI::UTILS::REMEDY::Kind::SETTING, "a setting"};
  Check(action(ACTION_SELECT_ITEM) && env.changed == 1 && env.raised == 1, "where a setting is what helps, OK is of that one");
  HADES_SOUND::told = Told::COVERED;
  d.FrameMove();
  hear(1.5, -20.0f);
  Check(action(ACTION_SELECT_ITEM) && env.changed == 1 && env.raised == 2, "... unless the voices are covered now: those first");
  HADES_SOUND::told = Told::CLEAR;
  theRemedy = {};
  now.from = From::COPY;
  hear(1.6, -20.0f);
  Check(action(ACTION_SELECT_ITEM) && env.raised == 2 && d.m_heldAt < 0, "what goes to a receiver is not in the hands of Kodi");
  now.from = From::OUTPUT;
  hear(1.7, -20.0f);

  // a level goes up at once and comes down as an eye can follow
  hear(2.0, -10.0f);
  Check(d.m_fall[0] == -10.0f, "louder: at once");
  hear(2.2, -60.0f);
  Check(std::abs(d.m_fall[0] + 19.0f) < 0.01f, "softer: 45 dB in a second");
  now.speakers = {1, 2, 3};
  hear(2.4, -60.0f);
  Check(d.m_fall[0] == -60.0f, "... and what fell of other speakers is not of these");

  // one reading, what goes on against it, and the two of them, with the action for it
  const int bars = d.bars;
  CGUIDialogHadesScopes::Hold();
  Check(d.m_heldAt == env.at && d.m_heldLength == 123000 && d.m_soundHeld && d.m_soundHeld->now.at == 2.4, "what is heard now is held");
  hear(5.0, -5.0f);
  Check(d.m_sound.now.at == 2.4 && d.m_fall[0] == -60.0f && d.m_soundNext.now.at == 5.0, "... and what comes after it waits");
  env.at = 8000;
  CGUIDialogHadesScopes::Hold();
  Check(d.m_heldAt < 0 && !d.m_soundHeld && d.m_other && d.m_other->at == 5000 && d.m_other->sound.now.at == 2.4 && d.m_other->heard[0] == -60.0f,
        "what goes on is seen against it");
  Check(d.m_sound.now.at == 5.0 && d.m_fall[0] == -5.0f && d.bars > bars, "... from what was heard last, at once");
  hear(6.0, -7.0f);
  Check(d.m_sound.now.at == 6.0 && d.m_other && d.m_other->sound.now.at == 2.4, "... and it goes on");
  CGUIDialogHadesScopes::Hold();
  hear(7.0, -8.0f);
  Check(d.m_heldAt == 8000 && d.m_other && d.m_sound.now.at == 6.0 && d.m_other->sound.now.at == 2.4, "the two of them");
  ++videoNumber;
  d.FrameMove();
  Check(d.m_heldAt == 8000 && d.m_other, "that nothing of the picture lets go");
  --videoNumber;
  CGUIDialogHadesScopes::Hold();
  Check(d.m_heldAt < 0 && !d.m_other && !d.m_soundHeld && d.m_sound.now.at == 7.0, "none again");

  // paused, OK is of the readings, and nothing new is heard: what the film says after it is what is seen against the first one
  env.paused = true;
  d.FrameMove();
  hear(7.1, -9.0f);
  Check(d.m_sound.now.at == 7.0, "what is heard last stays while the film is paused");
  const int before = env.raised;
  Check(action(ACTION_SELECT_ITEM) && d.m_soundHeld && env.raised == before, "paused, OK holds it");
  hear(7.1, -9.0f);
  hear(30.0, -11.0f); // (a step, or a seek, while it is paused)
  Check(d.m_soundNext.now.at == 7.1, "... and the first that is heard after it is the one that comes next");
  Check(action(ACTION_SELECT_ITEM) && d.m_other && d.m_other->sound.now.at == 7.0 && d.m_sound.now.at == 7.1, "... against it");
  Check(action(ACTION_SELECT_ITEM) && d.m_soundHeld && d.m_other && action(ACTION_SELECT_ITEM) && !d.m_other && d.m_heldAt < 0, "and as it was");
  env.paused = false;
  d.FrameMove();
  // while there is a reading, OK is of it as the film plays too, and says so: a remote control has no other key for it
  CGUIDialogHadesScopes::Hold();
  const auto ok = [&d] { return d.ReadingPill().find("    OK: ") != std::string::npos; };
  Check(d.m_soundHeld && ok() && action(ACTION_SELECT_ITEM) && d.m_other && d.m_heldAt < 0 && ok(), "it plays, one is held: OK goes to what is heard against it");
  Check(action(ACTION_SELECT_ITEM) && d.m_soundHeld && d.m_other && ok() && action(ACTION_SELECT_ITEM) && !d.m_other && d.m_heldAt < 0 && env.raised == before &&
            d.ReadingPill().empty(),
        "... to the two of them, and to none, and the voices are as they were");
  now = {};
  d.FrameMove();
  CGUIDialogHadesScopes::Hold();
  Check(d.m_heldAt < 0 && !d.m_soundHeld, "where nothing is heard there is nothing to hold");
  // and why nothing is heard is said again when it is another thing, though what is measured is the same: nothing
  const auto says = [&d](const char* why)
  {
    HADES_SOUND::clock += 0.1;
    d.m_wordsAt = env.now;
    d.m_wordsDue = false;
    const int told = d.soundWords;
    d.FrameMove();
    return std::pair(d.m_soundNothing == why, d.soundWords != told);
  };
  d.m_soundSince = HADES_SOUND::clock;
  Check(says("").first, "the first of it takes a moment: nobody is told to wait");
  HADES_SOUND::clock += 2.0;
  Check(says("waiting") == std::pair(true, true), "... until it takes more than that");
  Check(!says("waiting").second, "... and says it once");
  env.paused = true;
  d.FrameMove();
  Check(says("paused") == std::pair(true, true), "the film is paused");
  env.paused = false;
  d.FrameMove();
  env.plays = false;
  Check(says("unplayed") == std::pair(true, true), "another film, whose track cannot be played");
  env.tracks = 0;
  Check(says("none") == std::pair(true, true), "another one, without sound");
  env.tracks = 1;
  env.plays = true;
  now = {From::OUTPUT, 0, {9.0, {-20.0f, -20.0f}}, {1, 2}};
  d.FrameMove();

  // the room, that is large: up goes into it; its arrows turn it and OK goes round its speakers; back and down come out
  const auto keep = d.m_size;
  d.m_size = CGUIDialogHadesScopes::Size::NORMAL;
  Check(action(ACTION_MOVE_UP) && d.m_size == CGUIDialogHadesScopes::Size::LARGE && !d.m_inRoom, "larger first");
  Check(action(ACTION_MOVE_UP) && d.m_inRoom && room.yaw == room.YAW, "then in the room");
  Check(action(ACTION_MOVE_RIGHT) && room.yaw > room.YAW && d.m_view == CGUIDialogHadesScopes::View::SOUND, "aside turns it");
  Check(action(ACTION_MOVE_LEFT) && std::abs(room.yaw - room.YAW) < 1e-5f, "... and back");
  Check(action(ACTION_MOVE_UP) && room.pitch > 0.9f && action(ACTION_MOVE_UP) && room.pitch > 1.5f && room.yaw == 0.0f, "up looks from higher, until it is from above, with the screen at the top");
  Check(action(ACTION_MOVE_UP) && room.pitch > 1.5f, "... and no further");
  const int voices = env.raised;
  Check(action(ACTION_SELECT_ITEM) && room.chosen == 0u && action(ACTION_SELECT_ITEM) && room.chosen == 1u && env.raised == voices, "OK goes to the next speaker");
  Check(action(ACTION_SELECT_ITEM) && room.chosen == 2u && action(ACTION_SELECT_ITEM) && !room.chosen, "... round them");
  action(ACTION_SELECT_ITEM);
  Check(CGUIDialogHadesScopes::Dismiss(true) && !d.m_inRoom && !d.m_closing && !room.chosen && room.yaw == room.YAW && room.pitch == room.PITCH,
        "back comes out of the room, that is as it was, and closes nothing");
  action(ACTION_MOVE_UP);
  for (int i = 0; i < 3 && d.m_inRoom; ++i)
    action(ACTION_MOVE_DOWN);
  Check(!d.m_inRoom && d.m_size == CGUIDialogHadesScopes::Size::LARGE, "down from the lowest comes out too");
  Check(action(ACTION_MOVE_DOWN) && d.m_size == CGUIDialogHadesScopes::Size::NORMAL, "... and then it is smaller");
  d.m_size = CGUIDialogHadesScopes::Size::LARGE;
  d.hasRoom = false;
  Check(action(ACTION_MOVE_UP) && !d.m_inRoom, "where it cannot be drawn there is none to go into");
  d.hasRoom = true;
  action(ACTION_MOVE_UP);
  room.seats.clear();
  Check(action(ACTION_MOVE_LEFT) && !d.m_inRoom && d.m_view != CGUIDialogHadesScopes::View::SOUND, "... nor to stay in with nobody there");
  room.seats = {0, 1, 2};
  d.SetView(CGUIDialogHadesScopes::View::SOUND);
  d.m_size = keep;
  d.FrameMove();
  CGUIDialogHadesScopes::Hold();
  Check(d.m_soundHeld.has_value(), "held once more");
  env.raised = 0;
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
  full.stops = true;
  Check(back(ACTION_NAV_BACK) && full.stopped == 0, "a Back that stops the film closes the analyser first");
  d.Finish();
  Check(action(ACTION_NAV_BACK) && full.stopped == 1, "the next one stops the film");
  full.stops = false;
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
  for (int i = 0; i < 7; ++i)
  {
    Check(action(i % 2 ? ACTION_MOVE_RIGHT : ACTION_STEP_FORWARD), "right: the next view");
    seen += view() + (view() == "wave" ? "/" + mode() : "") + " ";
  }
  Check(seen == "wave/rgb wave/apart colours film all sound light ", "right goes round the views");
  seen.clear();
  for (int i = 0; i < 7; ++i)
  {
    Check(action(i % 2 ? ACTION_MOVE_LEFT : ACTION_STEP_BACK), "left: the view before");
    seen += view() + (view() == "wave" ? "/" + mode() : "") + " ";
  }
  Check(seen == "sound all film colours wave/apart wave/rgb light ", "left goes round them the other way");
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
    for (const char* key : {"", "open", "light", "colours", "film", "all", "luma", "rgb", "parade", "sound", "close"})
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
                                         {"colours", "colours", "rgb"}, {"film", "film", "rgb"}, {"all", "all", "rgb"}, {"sound", "sound", "rgb"}})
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
  env.paused = true;
  d.FrameMove();
  Check(d.props["hades.scopes.paused"] == "yes" && state() == "stopped", "pause is visible even after sampling stops");
  env.paused = false;
  d.FrameMove();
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

  reset();
  env.paused = true;
  command("light");
  Check(d.props["hades.scopes.paused"] == "yes", "opening on a paused video needs no measurement");
  d.Close(true);
  Check(d.props["hades.scopes.paused"].empty(), "closing releases the pause indicator");

  // Hold a measured position, not the player clock. Sampling must still run.
  reset();
  command("film");
  newest.measuredVideo = videoNumber;
  const auto hold = [&] { command("hold"); };
  measure(State::MEASURED, true, false);
  hold();
  Check(d.m_heldAt < 0, "an untimed reading cannot be held");
  newest.measuredSeconds = 3.125;
  measure(State::MEASURED, true, false);
  env.discMenu = true;
  hold();
  Check(d.m_heldAt < 0, "disc menu keeps the hold action");
  env.discMenu = false;
  if (d.m_heldAt >= 0)
    hold();
  env.modal = env.modalClosing = true;
  hold();
  Check(d.m_heldAt < 0, "closing modal keeps the hold action");
  env.modal = env.modalClosing = false;
  if (d.m_heldAt >= 0)
    hold();
  const auto clears = d.m_marks.clears;
  d.m_paint = true;
  hold();
  Check(d.m_heldAt == 3125 && d.m_heldLength == 123000 && !d.Paints() && d.m_marks.clears == clears + 1,
        "hold follows the measurement and drops its clipping mask");
  newest.measuredSeconds = 6.75;
  measure(State::MEASURED, true, false);
  Check(d.m_shown.measuredSeconds == 3.125 && running() && env.starts == 1 && !env.stops,
        "new readings leave the held graph intact");
  before = env.writes;
  said = d.words;
  env.paused = true;
  d.m_changed = false;
  d.FrameMove();
  Check(d.props["hades.scopes.paused"] == "yes" && d.m_changed && d.m_heldAt == 3125,
        "pause updates the icon without releasing the graph");
  d.m_changed = false;
  d.FrameMove();
  Check(!d.m_changed && d.words == said && env.writes == before + 1,
        "an unchanged pause adds no redraw, text or property write");
  env.paused = false;
  d.FrameMove();
  Check(d.props["hades.scopes.paused"].empty() && d.m_changed && d.m_heldAt == 3125 &&
            d.m_shown.measuredSeconds == 3.125 && !d.Paints() && d.words == said && env.writes == before + 2,
        "resuming clears the icon but keeps the held reading");
  hold();
  d.FrameMove();
  Check(d.m_heldAt < 0 && d.m_other && d.m_other->at == 3125 && d.m_shown.measuredSeconds == 6.75 && !d.Paints(),
        "the next one is the latest sample, against the one that was held");
  hold();
  hold();
  Check(d.m_heldAt < 0 && !d.m_other && d.Paints(), "and none is held in the end");
  hold();
  ++videoNumber;
  d.FrameMove();
  Check(d.m_heldAt < 0 && d.m_shown.state == State::WAITING, "a new film releases the previous graph");
  newest.measuredSeconds = 7.0;
  measure(State::MEASURED, true, false);
  hold();
  Check(d.m_heldAt < 0, "a stale reading cannot be held");
  // (3.1) OK, that every remote control has: the limits marked, the reading held, and as before
  reset();
  toggle();
  newest.measuredVideo = videoNumber;
  newest.measuredSeconds = 9.5;
  d.m_paint = false;
  d.m_size = Size::NORMAL;
  measure(State::MEASURED, true, false);
  Check(action(ACTION_SELECT_ITEM) && d.m_paint && d.m_heldAt < 0, "OK marks the limits first");
  Check(action(ACTION_SELECT_ITEM) && !d.m_paint && d.m_heldAt == 9500 && !d.Paints(), "OK again holds the reading, with no marks");
  // (3.1) ... then what goes on against it, then the two of them held, and as before
  newest.measuredSeconds = 12.0;
  measure(State::MEASURED, true, false);
  Check(d.m_shown.measuredSeconds == 9.5, "the one that is held stays");
  Check(action(ACTION_SELECT_ITEM) && d.m_heldAt < 0 && d.m_other && d.m_other->at == 9500 && d.m_other->shown.measuredSeconds == 9.5,
        "OK once more: it is the other one, and the film goes on against it");
  newest.measuredSeconds = 12.5;
  measure(State::MEASURED, true, false);
  Check(d.m_shown.measuredSeconds == 12.5 && !d.Paints(), "... with no marks over the picture");
  d.m_paint = true;
  Check(!d.Paints(), "... whatever was chosen of them");
  d.m_paint = false;
  Check(action(ACTION_SELECT_ITEM) && d.m_heldAt == 12500 && d.m_other && d.m_other->at == 9500, "again: the two of them stand still");
  newest.measuredSeconds = 14.0;
  measure(State::MEASURED, true, false);
  Check(d.m_shown.measuredSeconds == 12.5, "... both");
  Check(action(ACTION_SELECT_ITEM) && !d.m_paint && d.m_heldAt < 0 && !d.m_other, "and once more: as it was");
  action(ACTION_SELECT_ITEM), action(ACTION_SELECT_ITEM), action(ACTION_SELECT_ITEM);
  Check(d.m_other != nullptr, "compared again");
  command("colours");
  Check(!d.m_other && d.m_heldAt < 0, "another view begins without them");
  command("light");
  action(ACTION_SELECT_ITEM), action(ACTION_SELECT_ITEM), action(ACTION_SELECT_ITEM);
  ++videoNumber;
  d.FrameMove();
  Check(!d.m_other && d.m_heldAt < 0, "... and so does another film");
  newest.measuredVideo = videoNumber;
  newest.measuredSeconds = 9.5;
  measure(State::MEASURED, true, false);
  d.m_paint = true;
  ++videoNumber;
  Check(action(ACTION_SELECT_ITEM) && !d.m_paint && d.m_heldAt < 0, "with nothing to hold, OK takes the marks off");
  d.m_paint = false;

  // (3.1) The sound: OK makes the voices louder, and nothing of the picture is marked or held
  newest.measuredVideo = videoNumber;
  measure(State::MEASURED, true, false);
  command("sound");
  d.FrameMove();
  Check(view() == "sound" && d.m_soundOpen, "the view of the sound listens");
  int told = d.words, heard = d.soundWords;
  d.Words();
  Check(d.words == told && d.soundWords == heard + 1, "... and says the words of the sound, not those of the picture");
  d.m_paint = true;
  env.raised = 0;
  HADES_SOUND::heard = {From::OUTPUT, 0, {1.0, {-20.0f, -30.0f}}, {1, 2}};
  d.FrameMove();
  Check(action(ACTION_SELECT_ITEM) && env.raised == 1 && d.m_paint && d.m_heldAt < 0 && !d.Paints(),
        "OK there is of the voices: no mark over the picture, and none is lost");
  Sound(action);
  d.m_paint = true;
  command("light");
  d.FrameMove();
  Check(!d.m_soundHeld && !d.m_other && d.Paints(), "what was held of the sound is let go with its view");
  Check(!env.raised && action(ACTION_SELECT_ITEM) && !env.raised, "back at the light, OK is of the picture");
  d.m_paint = false;
  d.m_heldAt = -1;
  command("sound");
  d.FrameMove();
  d.Close(true);
  Check(!d.m_soundOpen, "closed, nothing listens any more");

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

  // A held reading owns its labels until the first live plot replaces it.
  command("light");
  newest.measuredVideo = videoNumber;
  newest.measuredSeconds = 10.125;
  measure(State::MEASURED, true, false);
  hold();
  env.now += 100;
  env.at = 93000;
  newest.measuredSeconds = 93.0;
  measure(State::MEASURED, true, false);
  Check(d.m_heldAt == 10125 && d.wordsGeneration == 1 && d.m_shown.generation == 1,
        "the held time and labels stay with their plot across a seek");
  hold();
  d.FrameMove();
  Check(d.m_heldAt < 0 && d.m_shown.generation == 2 && d.wordsGeneration == 2,
        "the first live plot after hold takes its own labels immediately");

  // Check one difference at a time, well inside the interval between numeric updates.
  const auto relabels = [&](Shown from, Shown to)
  {
    reset();
    command("light");
    newest = from;
    newest.generation = 0;
    measure(State::MEASURED, true, false);
    env.now += 100;
    newest = to;
    newest.generation = 1;
    measure(State::MEASURED, true, false);
    return d.m_shown.generation == 2 && d.wordsGeneration == 2;
  };
  const Shown plain;
  Shown raised;
  raised.scale.topNits = 4000.0;
  Check(relabels(plain, raised), "a taller scale moves its labels with its ticks");
  Shown percent;
  percent.scale.percent = true;
  Check(relabels(percent, plain), "a change of scale unit updates the title with the plot");
  Shown tvLed;
  tvLed.displayMaps = true;
  Check(relabels(plain, tvLed), "TV-led output removes screen figures with the first plot");
  Shown lowLatency = tvLed;
  lowLatency.lowLatency = true;
  Check(relabels(tvLed, lowLatency), "low-latency output labels its own readings right away");
  Shown target;
  target.limitNits = 650.0;
  Check(relabels(plain, target), "a new display limit moves its label with the line");
  Shown source;
  source.hasInput = source.inStats.valid = true;
  Check(relabels(plain, source), "input figures appear with a measured input");
  Shown hdr = source;
  hdr.input.hdr = true;
  Check(relabels(source, hdr), "a new film transfer keeps the right unit with the same output");
  Shown next;
  next.measuredVideo = 2;
  Check(relabels(plain, next), "a new video does not inherit labels from the previous one");
  measure(State::MEASURED, false, false);
  Check(state() == "waiting", "an invalid sample removes the measured label at once");
  reset();
  std::printf("SCOPEACTIONS %s (%d failed)\n", failures ? "FAILED" : "PASSED", failures);
  return failures ? 1 : 0;
}
