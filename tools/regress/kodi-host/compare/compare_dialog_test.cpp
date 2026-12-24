// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// The comparison of two picture profiles as the person drives it (dialogs/GUIDialogHadesCompare.cpp, run whole:
// compare_dialog_gen.py): how it is asked for, its two keys and no other, its question at the end, and each of the
// ways in which it ends by itself with the video as it was. Kodi's windows, its player and the profiles are made here.

#include "settings/HadesProfileCompare.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace P = KODI::SETTINGS::PROFILES;

// ---- the window ids and the actions (any numbers)
enum
{
  WINDOW_FULLSCREEN_VIDEO = 1,
  WINDOW_HOME,
  WINDOW_DIALOG_SELECT,
  WINDOW_DIALOG_VIDEO_OSD,
  WINDOW_DIALOG_FULLSCREEN_INFO,
  WINDOW_DIALOG_PLAYER_PROCESS_INFO,
  WINDOW_DIALOG_HADES_SCOPES,
  WINDOW_DIALOG_HADES_PLAYER_INFO,
  WINDOW_DIALOG_HADES_COMPARE
};
enum
{
  ACTION_SELECT_ITEM = 1,
  ACTION_SHOW_OSD,
  ACTION_MOUSE_LEFT_CLICK,
  ACTION_TOUCH_TAP,
  ACTION_NAV_BACK,
  ACTION_PREVIOUS_MENU,
  ACTION_SHOW_GUI,
  ACTION_MOUSE_RIGHT_CLICK,
  ACTION_PAUSE,
  ACTION_STEP_FORWARD
};
class CAction
{
public:
  explicit CAction(int id) : m_id(id) {}
  int GetID() const { return m_id; }

private:
  int m_id;
};

struct CVariant
{
  explicit CVariant(std::string v) : text(std::move(v)) {}
  std::string text;
};
struct StringUtils
{
  static std::string Format(const std::string& format, const std::string& name)
  {
    const auto at = format.find("{0:s}");
    return at == std::string::npos ? "?" : std::string(format).replace(at, 5, name);
  }
};

std::chrono::steady_clock::time_point g_now{std::chrono::hours(1)};
std::chrono::steady_clock::time_point TestNow()
{
  return g_now;
}

// ---- the player
struct CApplicationPlayer
{
  bool playing = true, paused = false;
  bool IsPlayingVideo() const { return playing; }
  bool IsPausedPlayback() const { return paused; }
  void Pause() { paused = !paused; }
};
const auto g_player = std::make_shared<CApplicationPlayer>();
namespace DVBRIDGE
{
unsigned int g_video = 5;
P::COMPARE::Route g_route = P::COMPARE::Route::DV_STANDARD;
unsigned int VideoNumber()
{
  return g_video;
}
P::COMPARE::Route PictureProfileRoute()
{
  return g_route;
}
} // namespace DVBRIDGE

// ---- the profiles, as settings/HadesProfilesKodi.h has them
namespace KODI::SETTINGS::PROFILES::COMPARE
{
enum class Begun
{
  NO,
  SAME,
  YES
};
std::vector<Chosen> g_choices;
size_t g_choiceNow = 0;
Begun g_begun = Begun::YES;
bool g_active = false, g_second = false, g_keeps = true;
int g_before = 0; //!< the one of the two that the video had (2: neither)
std::string g_first, g_other, g_kept = "-";
std::string NameOf(const Chosen& c)
{
  return c.none ? "none" : c.name + c.variant;
}
bool Active()
{
  return g_active;
}
bool Second()
{
  return g_second;
}
bool WasBefore(bool second)
{
  return g_before == static_cast<int>(second);
}
std::vector<Chosen> Choices(size_t& now, uint64_t& generation)
{
  now = g_choiceNow;
  generation = 11;
  return g_choices;
}
Begun Begin(const Chosen& a, const Chosen& b, uint64_t generation, Route route)
{
  if (generation != 11 || route != DVBRIDGE::g_route)
    return Begun::NO;
  g_first = NameOf(a);
  g_other = NameOf(b);
  g_second = false;
  g_kept = "-";
  g_active = g_begun == Begun::YES;
  return g_begun;
}
void Switch()
{
  g_second = !g_second;
}
void End(const char*)
{
  g_active = false;
}
bool Keep(bool second)
{
  g_active = false;
  if (g_keeps)
    g_kept = second ? g_other : g_first;
  return g_keeps;
}
} // namespace KODI::SETTINGS::PROFILES::COMPARE

// ---- the windows
struct CGUIDialogSelect
{
  std::vector<std::vector<std::string>> asked;
  std::vector<std::string> headings;
  std::vector<int> focusedFirst, marked;
  std::vector<std::function<int(CGUIDialogSelect&)>> answers; //!< the row, or -1: closed
  std::vector<std::string> rows;
  std::string heading;
  int selected = -1, focused = 0;
  bool confirmed = false, open = false;
  int closed = 0;

  void Reset()
  {
    rows.clear();
    heading.clear();
    selected = -1;
    focused = 0;
    confirmed = false;
  }
  void SetHeading(const CVariant& v) { heading = v.text; }
  void Add(const std::string& row) { rows.push_back(row); }
  void SetSelected(int row) { selected = row; }
  void SetFocusedRow(int row) { focused = row; }
  void Open()
  {
    asked.push_back(rows);
    headings.push_back(heading);
    // (the list opens at the row that has the mark, where one does)
    focusedFirst.push_back(selected >= 0 ? selected : focused);
    marked.push_back(selected);
    open = true;
    if (!answers.empty())
    {
      const auto answer = answers.front();
      answers.erase(answers.begin());
      const int row = answer(*this);
      confirmed = row >= 0;
      if (confirmed)
        selected = row;
    }
    open = false;
  }
  bool IsConfirmed() const { return confirmed; }
  int GetSelectedItem() const { return selected; }
  void Close()
  {
    ++closed;
    open = false;
  }
} g_select;

struct CGUIWindowManager
{
  int active = WINDOW_FULLSCREEN_VIDEO;
  int over = 0;
  int GetActiveWindow() const { return active; }
  bool HasModalDialog(bool) const { return g_select.open; }
  bool IsWindowActive(int id) const { return id == over; }
  template<class T>
  T* GetWindow(int id)
  {
    return id == WINDOW_DIALOG_SELECT ? &g_select : nullptr;
  }
} g_windows;

struct Strings
{
  std::string Get(uint32_t id) const { return id == 65935 ? "Keep {0:s}" : "#" + std::to_string(id); }
};
struct Resources
{
  Strings GetLocalizeStrings() const { return {}; }
};
struct Gui
{
  CGUIWindowManager& GetWindowManager() { return g_windows; }
} g_gui;
struct Components
{
  template<class T>
  std::shared_ptr<T> GetComponent() const
  {
    return g_player;
  }
};
struct CServiceBroker
{
  static Resources GetResourcesComponent() { return {}; }
  static Components GetAppComponents() { return {}; }
  static Gui* GetGUI() { return &g_gui; }
};
struct CGUIUtils
{
  static std::string GetHadesString(int id, int) { return id == 60802 ? "None" : "#" + std::to_string(id); }
};
std::vector<std::string> g_toasts, g_boxes;
struct CGUIDialogKaiToast
{
  enum Type
  {
    Info
  };
  static void QueueNotification(Type, const std::string& heading, const std::string& text)
  {
    g_toasts.push_back(heading + "|" + text);
  }
};
namespace KODI::MESSAGING::HELPERS
{
void ShowOKDialogText(const CVariant& heading, const CVariant& text)
{
  g_boxes.push_back(heading.text + "|" + text.text);
}
} // namespace KODI::MESSAGING::HELPERS

class CGUIDialogHadesOverlay
{
public:
  CGUIDialogHadesOverlay(int, const char*, const char*) {}
  virtual ~CGUIDialogHadesOverlay() = default;
  virtual bool OnAction(const CAction&) = 0;
  virtual void UpdateVisibility() = 0;
  bool IsDialogRunning() const { return running; }
  void Open() { running = true; }
  void Close() { running = false; }
  void SetProperty(const std::string& key, const std::string& value) { properties[key] = value; }

  bool running = false;
  std::map<std::string, std::string> properties;
};

#include "compare_dialog.inc"

namespace
{
int g_failed = 0;

void Check(bool ok, const char* what)
{
  g_failed += !ok;
  std::printf("%s%s\n", ok ? "ok   " : "FAIL ", what);
}

using D = CGUIDialogHadesCompare;
using Rows = std::vector<std::string>;

int Row(int row)
{
  g_select.answers.push_back([row](CGUIDialogSelect&) { return row; });
  return row;
}

void Fresh()
{
  g_windows = {};
  g_select = {};
  *g_player = {};
  g_toasts.clear();
  g_boxes.clear();
  DVBRIDGE::g_video = 5;
  P::COMPARE::g_begun = P::COMPARE::Begun::YES;
  P::COMPARE::g_active = P::COMPARE::g_second = false;
  P::COMPARE::g_before = 0;
  P::COMPARE::g_keeps = true;
  P::COMPARE::g_first = P::COMPARE::g_other = "";
  P::COMPARE::g_kept = "-";
  P::COMPARE::g_choices = {{false, "Cinema"}, {false, "Night"}, {true, {}}};
  P::COMPARE::g_choiceNow = 0;
}

//! Cinema (what the video has) and Night, over the video
void Start(D& dialog)
{
  dialog.UpdateVisibility(); // (what is left of the one before)
  Fresh();
  Row(0);
  Row(0);
  D::Ask();
  dialog.UpdateVisibility();
}
} // namespace

int main()
{
  D dialog;
  Fresh();
  Check(D::Offered(), "it is offered over the video with profiles to compare");
  g_windows.active = WINDOW_HOME;
  Check(!D::Offered(), "... not from another window");
  Fresh();
  P::COMPARE::g_choices.resize(1);
  Check(!D::Offered() && !D::Ask() && g_select.asked.empty(), "... nor with one thing alone");

  // ---- the two
  Fresh();
  P::COMPARE::g_choiceNow = 1;
  Row(2);
  Row(1);
  Check(D::Ask() && g_select.asked == std::vector<Rows>{{"Cinema", "Night", "None"}, {"Cinema", "Night"}},
        "the first of all, the second of the rest");
  Check(g_select.focusedFirst == std::vector<int>{1, 1} && g_select.marked == g_select.focusedFirst &&
            P::COMPARE::g_first == "none" &&
            P::COMPARE::g_other == "Night",
        "what the video has now is marked in both lists, and the rows are the profiles that they name");
  dialog.UpdateVisibility();
  P::COMPARE::End("");
  dialog.UpdateVisibility();

  Fresh();
  P::COMPARE::g_choices = {{false, "Night", "1"}, {false, "Night", "2"}, {true, {}}};
  Row(0);
  Row(1);
  D::Ask();
  Check(g_select.asked[0] == Rows{"1. Night", "2. Night", "None"}, "two of one name are numbered, as in the video settings");
  Check(g_select.focusedFirst == std::vector<int>{0, 0} && g_select.marked == std::vector<int>{0, -1},
        "what the video has now is the first: no other one is marked in the second list");
  P::COMPARE::End("");
  dialog.UpdateVisibility();

  Fresh();
  P::COMPARE::g_choices = {{false, "Cinema"}, {true, {}}};
  P::COMPARE::g_choiceNow = 1;
  Check(D::Ask() && g_select.asked.empty() && P::COMPARE::g_first == "none" && P::COMPARE::g_other == "Cinema",
        "with two there is nothing to ask, and what the video has goes first");
  P::COMPARE::End("");
  dialog.UpdateVisibility();

  for (const int closedAt : {0, 1})
  {
    Fresh();
    if (closedAt)
      Row(0);
    Row(-1);
    Check(!D::Ask() && !P::COMPARE::g_active && P::COMPARE::g_first.empty(),
          closedAt ? "the second list closed: nothing starts" : "the first list closed: nothing starts");
  }
  Fresh();
  Row(0);
  Row(0);
  P::COMPARE::g_begun = P::COMPARE::Begun::SAME;
  Check(!D::Ask() && g_boxes == Rows{"#65930|#65937"}, "two that give the same picture are told, not compared");
  Fresh();
  Row(0);
  Row(0);
  P::COMPARE::g_begun = P::COMPARE::Begun::NO;
  Check(!D::Ask() && g_boxes.empty(), "a video that changed meanwhile starts nothing");

  // ---- over the video
  Start(dialog);
  Check(dialog.running && dialog.properties["hades.compare.a"] == "Cinema" &&
            dialog.properties["hades.compare.b"] == "Night" && dialog.properties["hades.compare.on"] == "a",
        "the names are over the video, and which one is on");
  bool all = true;
  for (const int id : {ACTION_SELECT_ITEM, ACTION_SHOW_OSD, ACTION_MOUSE_LEFT_CLICK, ACTION_TOUCH_TAP})
  {
    const bool was = P::COMPARE::g_second;
    all = all && D::OnPlayerAction(CAction(id)) && P::COMPARE::g_second != was;
  }
  D::OnPlayerAction(CAction(ACTION_SHOW_OSD));
  dialog.UpdateVisibility();
  Check(all && dialog.properties["hades.compare.on"] == "b", "OK goes from one to the other, and the window follows");
  Check(!D::OnPlayerAction(CAction(ACTION_PAUSE)) && !D::OnPlayerAction(CAction(ACTION_STEP_FORWARD)),
        "the other keys are the player's");
  g_windows.active = WINDOW_HOME;
  Check(!D::OnPlayerAction(CAction(ACTION_SELECT_ITEM)), "and all of them in another window");
  g_windows.active = WINDOW_FULLSCREEN_VIDEO;
  g_windows.over = WINDOW_DIALOG_VIDEO_OSD;
  dialog.UpdateVisibility();
  const bool away = !dialog.running;
  g_windows.over = 0;
  dialog.UpdateVisibility();
  Check(away && dialog.running, "it makes way for the controls of the player");

  // ---- its end, asked for
  Row(0);
  D::OnPlayerAction(CAction(ACTION_NAV_BACK));
  dialog.UpdateVisibility();
  Check(g_select.asked.back() == Rows{"#65934", "Keep Night", "#65936"} && g_select.focusedFirst.back() == 0 &&
            g_select.marked.back() == -1,
        "Back asks what stays: as it was first, and no row for the one that the video had");
  Check(!P::COMPARE::g_active && P::COMPARE::g_kept == "-" && !dialog.running && g_toasts.empty(),
        "left as it was: nothing kept, nothing said");
  Start(dialog);
  P::COMPARE::g_before = 2;
  Row(-1);
  D::OnPlayerAction(CAction(ACTION_PREVIOUS_MENU));
  Check(g_select.asked.back() == Rows{"#65934", "Keep Cinema", "Keep Night", "#65936"} && !P::COMPARE::g_active &&
            P::COMPARE::g_kept == "-",
        "the question closed leaves it as it was");
  Start(dialog);
  Row(1);
  D::OnPlayerAction(CAction(ACTION_SHOW_GUI));
  dialog.UpdateVisibility();
  Check(P::COMPARE::g_kept == "Night" && g_toasts == Rows{"#60800|Night"} && !dialog.running,
        "one kept: that one, and its name said");
  Start(dialog);
  P::COMPARE::g_before = 2;
  Row(1);
  D::OnPlayerAction(CAction(ACTION_NAV_BACK));
  Check(P::COMPARE::g_kept == "Cinema", "the first kept, where the video had neither");
  Start(dialog);
  Row(2);
  D::OnPlayerAction(CAction(ACTION_NAV_BACK));
  dialog.UpdateVisibility();
  Check(P::COMPARE::g_active && dialog.running, "go on comparing: it is still on");
  P::COMPARE::g_keeps = false;
  Row(1);
  D::OnPlayerAction(CAction(ACTION_NAV_BACK));
  dialog.UpdateVisibility();
  Check(P::COMPARE::g_kept == "-" && g_toasts == Rows{"#65930|#65938"}, "one that cannot be kept is not said to be");

  // ---- its end by itself
  Start(dialog);
  g_player->paused = true;
  dialog.UpdateVisibility();
  Check(!P::COMPARE::g_active && !dialog.running && g_toasts == Rows{"#65930|#65938"},
        "a pause ends it, and the person is told");
  Start(dialog);
  g_player->playing = false;
  dialog.UpdateVisibility();
  Check(!P::COMPARE::g_active && !dialog.running && g_toasts.empty(), "a stop ends it, with nothing to say");
  Start(dialog);
  DVBRIDGE::g_video = 6;
  dialog.UpdateVisibility();
  Check(!P::COMPARE::g_active && g_toasts.empty(), "so does another video");
  Start(dialog);
  g_windows.active = WINDOW_HOME;
  dialog.UpdateVisibility();
  Check(!P::COMPARE::g_active && !dialog.running, "so does leaving the video for the menus");
  Start(dialog);
  P::COMPARE::End("the display was put to sleep");
  dialog.UpdateVisibility();
  Check(!dialog.running, "ended by the display, its window goes");
  Start(dialog);
  g_select.answers.push_back(
      [&dialog](CGUIDialogSelect& select)
      {
        g_player->paused = true;
        dialog.UpdateVisibility();
        return select.closed ? -1 : 1;
      });
  D::OnPlayerAction(CAction(ACTION_NAV_BACK));
  Check(g_select.closed == 1 && P::COMPARE::g_kept == "-", "a pause during the question closes it: nothing is kept");
  Start(dialog);
  g_select.answers.push_back(
      [](CGUIDialogSelect&)
      {
        P::COMPARE::End("");
        return 1;
      });
  D::OnPlayerAction(CAction(ACTION_NAV_BACK));
  Check(P::COMPARE::g_kept == "-", "an answer that comes late keeps nothing");

  // ---- from a video that was paused for the menu
  dialog.UpdateVisibility();
  Fresh();
  g_player->paused = true;
  Row(0);
  Row(0);
  D::Ask();
  Check(!g_player->paused, "a paused video plays again");
  g_player->paused = true; // (it takes a moment)
  dialog.UpdateVisibility();
  const bool waits = P::COMPARE::g_active;
  g_player->paused = false;
  dialog.UpdateVisibility();
  Check(waits && P::COMPARE::g_active, "... and has a moment for it");
  Fresh();
  dialog.UpdateVisibility();
  g_player->paused = false;
  Row(0);
  Row(0);
  D::Ask();
  g_player->paused = true;
  g_now += std::chrono::seconds(4);
  dialog.UpdateVisibility();
  Check(!P::COMPARE::g_active, "... but no more than that");

  std::printf("%s\n", g_failed ? "SOME FAILED" : "ALL PASSED");
  return g_failed ? 1 : 0;
}
