/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "settings/HadesProfilesFile.h"
#include "windowing/gbm/DVPeak.h"

#include <atomic>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;
namespace
{
int checks{}, failures{};
void Need(bool pass, const std::string& what)
{
  ++checks;
  if (!pass)
  {
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
  }
  else
    std::printf("ok: %s\n", what.c_str());
}

enum { LOGINFO, LOGERROR, LOGWARNING, WINDOW_DIALOG_SELECT, WINDOW_LOGIN_SCREEN };
struct CLog
{
  template<typename... T> static void Log(T&&...) {}
};

struct CSpecialProtocol
{
  static inline void* m_profileManager{};
  static inline std::string path;
  static void SetProfilePath(const std::string&);
  static void UnregisterProfileManager();
  static std::shared_ptr<const std::string> ProfileDirectory();
  static void SetPath(const std::string&, const std::string& dir) { path = dir; }
  static std::string GetPath(const std::string&) { return path; }
  static std::string TranslatePath(const std::string& name)
  {
    constexpr std::string_view from = "special://profile/";
    return name.starts_with(from) ? path + name.substr(from.size()) : name;
  }
};

// PROFILE_DIRECTORY

// Each dialog runs its callback before the caller receives the result, including on Back.
struct Answer
{
  std::string dialog;
  int result;
  std::function<void()> callback{};
};
std::deque<Answer> steps;
std::vector<std::string> notices, questions;
std::vector<std::vector<std::string>> menus;
std::vector<int> offered; // the row that each menu opens on, -1 where it has none
std::vector<std::pair<std::string, int>> focused; // and the one it opens on without a mark
bool switched{}, late{}, wrong{}, switching{}, login{};
std::string folder, input;
int Reply(const std::string& dialog)
{
  if (switched)
    late = true;
  if (steps.empty())
    return -1;
  const auto step = steps.front();
  steps.pop_front();
  wrong |= step.dialog != dialog;
  if (step.callback)
    step.callback();
  return step.result;
}
struct CGUIDialogSelect
{
  std::string title;
  std::vector<std::string> rows;
  int result{}, selected{-1}, row{-1};
  void Reset()
  {
    rows.clear();
    selected = row = -1;
  }
  void SetHeading(const std::string& name) { title = name; }
  void Add(const std::string& name) { rows.push_back(name); }
  void SetSelected(int at) { selected = at; }
  void SetFocusedRow(int at) { row = at; }
  void Open()
  {
    menus.push_back(rows);
    offered.push_back(selected);
    focused.push_back({title, row});
    result = Reply(title);
    if (result >= static_cast<int>(rows.size()))
      throw std::runtime_error("Choice outside the offered list");
  }
  bool IsConfirmed() const { return result >= 0; }
  int GetSelectedItem() const { return result; }
};
using CVariant = std::string;
using CMediaSource = int;
struct CGUIKeyboardFactory
{
  static bool ShowAndGetInput(std::string& name, const CVariant&, bool)
  {
    name = "Renamed";
    return Reply("keyboard") > 0;
  }
};
struct CGUIDialogNumeric
{
  static bool ShowAndGetNumber(std::string& value, const std::string&)
  {
    value = "300";
    return Reply("number") > 0;
  }
};
struct CGUIDialogFileBrowser
{
  static bool ShowAndGetDirectory(const std::vector<int>&, const CVariant&, std::string& out, bool)
  {
    out = folder;
    return Reply("folder") > 0;
  }
  static bool ShowAndGetFile(const std::vector<int>&, const std::string&, const CVariant&, std::string& out)
  {
    out = input;
    return Reply("file") > 0;
  }
};
struct CDateTime
{
  static CDateTime GetCurrentDateTime() { return {}; }
  int GetYear() const { return 2026; }
  int GetMonth() const { return 1; }
  int GetDay() const { return 2; }
};
struct CServiceBroker
{
  bool IsSwitchingProfile() const { return switching; }
  int GetActiveWindow() const { return login ? WINDOW_LOGIN_SCREEN : 0; }
  static CServiceBroker* GetGUI() { static CServiceBroker gui; return &gui; }
  static CServiceBroker& GetMediaManager() { return *GetGUI(); }
  CServiceBroker& GetWindowManager() { return *this; }
  template<class T> T* GetWindow(int) { static T view; return &view; }
  void GetLocalDrives(std::vector<int>&) const {}
  void GetRemovableDrives(std::vector<int>&) const {}
};
struct CGUIUtils
{
  static std::string GetHadesString(uint32_t id, uint32_t) { return std::to_string(id); }
};
namespace StringUtils
{
void Trim(std::string&) {}
template<typename... Args> std::string Format(const std::string& text, const Args&... args)
{
  std::ostringstream out;
  out << text;
  ((out << ' ' << args), ...);
  return out.str();
}
} // namespace StringUtils
namespace HELPERS
{
enum class DialogResponse { CHOICE_CANCELLED, CHOICE_NO, CHOICE_YES };
void ShowOKDialogText(const CVariant&, const CVariant& text)
{
  late |= switched;
  notices.push_back(text);
}
DialogResponse ShowYesNoDialogText(const CVariant& title, const CVariant& text,
                                   const CVariant& no = {}, const CVariant& yes = {})
{
  if (!no.empty() || !yes.empty() || text.starts_with("60808"))
    wrong |= title != "60805" || no != "222" || yes != "115";
  questions.push_back(text);
  const int result = Reply("confirm");
  return result < 0 ? DialogResponse::CHOICE_CANCELLED :
         result > 0 ? DialogResponse::CHOICE_YES : DialogResponse::CHOICE_NO;
}
} // namespace HELPERS
} // namespace

namespace KODI::UTILS
{
struct DisplayIdentity
{
  bool Known() const { return false; }
  uint16_t maker{}, product{};
  std::string model;
};
struct CDrivenDisplay { static DisplayIdentity Get() { return {}; } };
} // namespace KODI::UTILS

namespace KODI::SETTINGS::PROFILES
{
// EDITOR_KEYS

enum class SettingType { Integer, Boolean };
enum class SettingOptionsType { Unknown, Static, Dynamic };
struct CSetting
{
  std::string key;
  bool visible{true}, available{true};
  SettingType type{SettingType::Integer};
  SettingType GetType() const { return type; }
  const std::string& GetId() const { return key; }
  bool MeetsRequirements() const { return available; }
  bool IsVisible() const { return visible; }
  bool chosen{}; // (somebody set it)
  bool IsDefault() const { return !chosen; }
};
struct CSettingBool : CSetting
{
  bool on{};
  bool GetValue() const { return on; }
};
struct TranslatableIntegerSettingOption { int value, label; };
using TranslatableIntegerSettingOptions = std::vector<TranslatableIntegerSettingOption>;
struct CSettingInt : CSetting
{
  int low{0}, high{2}, step{1}, value{1};
  int GetValue() const { return value; }
  int GetMinimum() const { return low; }
  int GetMaximum() const { return high; }
  int GetStep() const { return step; }
  bool CheckValidity(int n) const { return n >= GetMinimum() && n <= GetMaximum(); }
  // (none of these has its options made as they are asked for)
  struct Dynamic { std::string label; int value; };
  SettingOptionsType GetOptionsType() const { return SettingOptionsType::Unknown; }
  std::shared_ptr<CSettingInt> Clone(const std::string&) const { return std::make_shared<CSettingInt>(*this); }
  void SetCallback(void*) {}
  std::vector<Dynamic> UpdateDynamicOptions() const { return {}; }
  TranslatableIntegerSettingOptions GetTranslatableOptions() const
  {
    if (key.empty())
      return {{0, 0}, {1, 1}, {2, 2}};
    return {};
  }
};

struct Level
{
  std::string id;
  int low, high, step, value;
};
struct CSettings
{
  static constexpr const char* SETTING_VIDEOSCREEN_HADESCURVE = "videoscreen.hadescurve";
  static constexpr const char* SETTING_VIDEOSCREEN_HADESFILMPEAK = "videoscreen.hadesfilmpeak";
  // BRIGHTNESS_KEYS
  std::array<Level, 6> levels{
      // BRIGHTNESS_LEVELS
  };
  std::array<std::shared_ptr<CSettingInt>, 6> numbers{};
  void ShowBrightness()
  {
    for (size_t i = 0; i < levels.size(); ++i)
    {
      auto number = std::make_shared<CSettingInt>();
      number->key = levels[i].id;
      number->low = levels[i].low;
      number->high = levels[i].high;
      number->step = levels[i].step;
      number->value = levels[i].value;
      numbers[i] = number;
    }
  }
  // (what turns on the modes of the first three)
  std::shared_ptr<CSettingBool> lowLatency, v40;
  std::shared_ptr<CSettingInt> map;
  std::string text;
  int writes{}, copies{};
  bool veto{}, ignore{};
  std::function<bool()> beforeSave;
  std::function<void()> afterSave;
  std::shared_ptr<CSetting> GetSetting(const std::string& id) const
  {
    for (size_t i = 0; i < levels.size(); ++i)
      if (id == levels[i].id)
        return numbers[i];
    if (id == SETTING_VIDEOSCREEN_HADESDVLLMANUAL)
      return lowLatency;
    if (id == SETTING_VIDEOSCREEN_HADESDVCM40MANUAL)
      return v40;
    if (id == SETTING_VIDEOSCREEN_HADESDVHDR10MAP)
      return map;
    return id == SETTING_TEXT || id == Settings()[0] ? std::make_shared<CSettingInt>() : nullptr;
  }
  int GetInt(const std::string& id) const
  {
    const auto s = GetSetting(id);
    return s ? std::static_pointer_cast<CSettingInt>(s)->GetValue() : 0;
  }
  bool SetInt(const std::string& id, int value)
  {
    ++copies;
    const auto s = GetSetting(id);
    if (!s || veto)
      return false;
    if (!ignore)
      std::static_pointer_cast<CSettingInt>(s)->value = value;
    return true;
  }
  std::string GetString(const std::string&) const { return text; }
  bool SetString(const std::string& id, const std::string& value)
  {
    if (id != SETTING_TEXT)
      throw std::runtime_error("Unexpected setting");
    ++writes;
    if (beforeSave && !beforeSave())
      return false;
    text = value;
    if (afterSave)
      afterSave();
    return true;
  }
};
std::shared_ptr<CSettings> store = std::make_shared<CSettings>();
std::shared_ptr<CSettings> SettingsNow() { return store; }
std::string Text(uint32_t id) { return std::to_string(id); }
std::string Label(int id) { return std::to_string(id); }
std::string VideoLabel(uint32_t id) { return Text(id); }
std::string FormatName(Format) { return "format"; }
std::string PeakName(const PeakRange&) { return "peak"; }
std::string DisplayName(const Display&) { return "display"; }
std::string SettingName(const CSettings&, const std::string& id) { return id; }
std::string ValueName(const CSettings&, const std::string&, int value)
{
  return std::to_string(value) + " cd/m²";
}

// VALIDATION

// EDITOR_CODE

namespace
{
std::string firstDir, secondDir;
std::string Rule(const std::string& name, int value = 1)
{
  Profile profile;
  profile.name = name;
  profile.sets = {{Settings()[0], value}};
  profile.video = {3840, 2160, 47952, Scan::PROGRESSIVE};
  return Serialize({profile});
}

void Begin()
{
  switched = late = wrong = switching = login = false;
  notices.clear();
  questions.clear();
  menus.clear();
  offered.clear();
  focused.clear();
  CSpecialProtocol::SetProfilePath(firstDir);
  *store = {};
  store->text = Rule("First");
}

void Change(bool samePath)
{
  switched = true;
  CSpecialProtocol::SetProfilePath(samePath ? firstDir : secondDir);
  store->text = Rule("Second", 2);
}

void Run(const std::deque<Answer>& script)
{
  steps = script;
  Edit();
  if (!steps.empty() || wrong)
    throw std::runtime_error("The editor did not visit the expected dialogs");
}

void RunCopy(const std::deque<Answer>& script)
{
  steps = script;
  CopyPeak();
  if (!steps.empty() || wrong)
    throw std::runtime_error("The copy did not visit the expected dialogs");
}

void TestEditor()
{
  const std::string first = Rule("First");
  const std::string second = Rule("Second", 2);
  const std::string incoming = Rule("Imported", 0);
  const std::string backup = firstDir + FILES::BACKUP_NAME;
  const std::string otherBackup = secondDir + FILES::BACKUP_NAME;
  const std::string out = folder + "/" + FILES::DefaultName(2026, 1, 2);
  const auto put = [](const std::string& path, const std::string& text)
  {
    std::ofstream file(path);
    if (!(file << text << '\n'))
      throw std::runtime_error("Could not write test data");
  };
  put(input, incoming);
  put(otherBackup, second);
  Begin();
  Run({{"60570", 2}, {"folder", 1}});
  Need(FILES::ReadLocal(out).bytes == first + "\n" && notices.size() == 1 &&
           notices[0].find(out) != std::string::npos,
       "export writes exactly this account's rules");
  fs::remove(out);
  Run({{"60570", 3}, {"file", 1}, {"confirm", 1}});
  Need(questions.size() == 1 && questions[0].ends_with("Imported") &&
           FILES::ReadLocal(backup).bytes == first + "\n" && store->text == incoming,
       "import confirms the incoming names and retains a private undo");
  Run({{"60570", 4}, {"confirm", 1}});
  Need(store->text == first && store->writes == 2 && !fs::exists(backup) &&
           FILES::ReadLocal(otherBackup).bytes == second + "\n",
       "undo restores the original video conditions and consumes only its own copy");

  Begin();
  Run({{"60570", 0}, {"First", 0}, {"keyboard", 1}});
  Need(store->text == Rule("Renamed") && store->writes == 1, "a confirmed rename is saved");
  Run({{"60570", 0}, {"Renamed", 11}, {"confirm", 1}});
  Need(store->text.empty() && store->writes == 2, "a confirmed removal is saved");
  const std::deque<Answer> add{{"60570", 1}, {"60674", 0}, {"60675", 0}, {"60676", 0},
                               {"60584", 0}, {Settings()[0], 1}, {"keyboard", -1}};
  Begin();
  Run(add);
  const auto more = Parse(store->text);
  Need(more && more->size() == 2 && more->back().name == "60657 2" && store->writes == 1,
       "Back on a new name retains the suggested name in the same account");

  for (const int reply : {-1, 0})
  {
    Begin();
    Run({{"60570", 3}, {"file", 1}, {"confirm", reply}});
    Need(store->writes == 0 && !fs::exists(backup) && notices.empty(),
         reply < 0 ? "Back cancels the import" : "No declines the import");
  }
  put(backup, incoming);
  Begin();
  store->beforeSave = [] { return false; };
  Run({{"60570", 4}, {"confirm", 1}});
  Need(store->text == first && FILES::ReadLocal(backup).bytes == incoming + "\n" &&
           notices == std::vector<std::string>{"60653"}, "undo failure keeps the recovery copy");
  Run({{"60570", 3}, {"file", 1}, {"confirm", 1}});
  Need(store->text == first && FILES::ReadLocal(backup).bytes == incoming + "\n" &&
           !fs::exists(backup + ".import") && notices.size() == 2,
       "save failure does not replace an earlier undo");
  put(input, Rule("Invalid", 5));
  Begin();
  Run({{"60570", 3}, {"file", 1}});
  Need(questions.empty() && !store->writes && notices.size() == 1 && notices.front().starts_with("60788"),
       "a value outside a setting's options never reaches the confirmation dialog");
  put(input, incoming);

  for (const bool same : {false, true})
  {
    const std::string label = same ? " on reopening the same directory" : " on changing accounts";
    const auto check = [&](std::deque<Answer> script, const std::string& prompt)
    {
      Begin();
      script.back().callback = [&] { Change(same); };
      Run(script);
      Need(switched && !late && store->text == second && !store->writes && !fs::exists(out) &&
               FILES::ReadLocal(backup).bytes == incoming + "\n" &&
               FILES::ReadLocal(otherBackup).bytes == second + "\n" &&
               !fs::exists(backup + ".import") && !fs::exists(otherBackup + ".import"),
           prompt + label);
      if (fs::exists(out))
        fs::remove(out);
      put(backup, incoming);
      put(otherBackup, second);
    };
    check({{"60570", 0}}, "ignore an earlier selection");
    check({{"60570", 0}, {"First", -1}}, "do not reopen the previous list");
    check({{"60570", 0}, {"First", 0}, {"keyboard", -1}}, "close the previous editor");
    check({{"60570", 0}, {"First", 0}, {"keyboard", 1}}, "discard a rename");
    check({{"60570", 0}, {"First", 11}, {"confirm", 1}}, "discard a removal");
    check({{"60570", 0}, {"First", 2}, {"60675", 3}}, "do not ask for an old peak range");
    check({{"60570", 0}, {"First", 2}, {"60675", 3}, {"number", 1}}, "discard numeric input");
    check(add, "do not create a rule with a suggested name");
    check({{"60570", 2}, {"folder", 1}}, "do not export cached names");
    check({{"60570", 3}, {"file", 1}}, "do not preview a previous selection");
    check({{"60570", 3}, {"file", 1}, {"confirm", 1}}, "discard a pending import");
    check({{"60570", 4}, {"confirm", 1}}, "retain a pending undo");
  }
  fs::remove(backup);
  for (bool change : {false, true})
  {
    Begin();
    // Refuse publication of Undo after saving. An account switch must also stop rollback.
    store->afterSave = [&]
    {
      if (store->writes == 1)
      {
        fs::create_directory(backup);
        if (change)
          Change(false);
      }
    };
    Run({{"60570", 3}, {"file", 1}, {"confirm", 1}});
    if (change)
      Need(!late && store->writes == 1 && store->text == second &&
               FILES::ReadLocal(backup + ".import").bytes == first + "\n",
           "failed publication does not roll a previous account into the current one");
    else
      Need(store->writes == 2 && store->text == first && !fs::exists(backup + ".import"),
           "failed publication restores the previous rules in the same account");
    fs::remove(backup);
    fs::remove(backup + ".import");
  }
  Begin();
  Run({{"60570", 0}, {"First", 0}, {"keyboard", 1, [] { switched = switching = true; }}});
  Need(!late && !store->writes && store->text == first, "reject input while the old path is still active");
  Begin();
  Run({{"60570", 2}, {"folder", 1, [] { switched = login = true; }}});
  Need(!late && !fs::exists(out), "never return to the old editor on the login screen");
  fs::remove(out);
  Begin();
  CSpecialProtocol::UnregisterProfileManager();
  Run({});
  Need(!CSpecialProtocol::ProfileDirectory() && menus.empty() && !store->writes,
       "no editor during logout");
  fs::remove(otherBackup);
  fs::remove(input);
}

namespace
{
// Every row of a rule changes its own condition and nothing else, and opens on what the rule has now
void TestConditions()
{
  const auto edit = [](const std::string& what, const std::string& before, int row, std::deque<Answer> script,
                       int now, const auto& change)
  {
    std::vector<Profile> want = *Parse(before);
    change(want.front());
    Begin();
    store->text = before;
    script.push_front({"First", row});
    script.push_front({"60570", 0});
    Run(script);
    Need(store->text == Serialize(want) && store->writes == (store->text != before) && offered.at(2) == now, what);
  };
  const std::string rule = Rule("First");
  const std::string setting = Settings()[0];
  const auto nothing = [](Profile&) {};
  std::vector<Profile> typed = *Parse(rule);
  typed.front().video.width = 3832;

  edit("the format", rule, 1, {{"60674", 2}}, 0, [](Profile& p) { p.format = Formats()[2].format; });
  edit("a peak up to a level", rule, 2, {{"60675", 1}, {"number", 1}}, 0,
       [](Profile& p) { p.peak = {false, 0, 300}; });
  edit("a peak above a level", rule, 2, {{"60675", 2}, {"number", 1}}, 0,
       [](Profile& p) { p.peak = {false, 300, 0}; });
  edit("no range that ends where it starts", rule, 2, {{"60675", 3}, {"number", 1}, {"number", 1}}, 0, nothing);
  Need(notices == std::vector<std::string>{"60653"}, "that range is refused aloud");
  edit("a width of the list", rule, 4, {{"65830", 3}}, 5, [](Profile& p) { p.video.width = 1920; });
  edit("any height", rule, 5, {{"65831", 0}}, 6, [](Profile& p) { p.video.height = 0; });
  edit("the last height of the list", rule, 5, {{"65831", 7}}, 6, [](Profile& p) { p.video.height = 4320; });
  edit("a typed width", rule, 4, {{"65830", 8}, {"number", 1}}, 5, [](Profile& p) { p.video.width = 300; });
  edit("Back while typing a height", rule, 5, {{"65831", 8}, {"number", -1}}, 6, nothing);
  edit("a width out of the list opens on the typed one", Serialize(typed), 4, {{"65830", -1}}, 8, nothing);
  edit("the frame rate", rule, 6, {{"65832", 1}}, 6, [](Profile& p) { p.video.milliFps = 23976; });
  edit("the scan", rule, 7, {{"65833", 2}}, 1, [](Profile& p) { p.video.scan = Scan::INTERLACED; });
  edit("a video shown in 3D", rule, 8, {{"66989", 2}}, 0, [](Profile& p) { p.video.views = Views::IN_3D; });
  edit("a video shown in 2D", rule, 8, {{"66989", 1}}, 0, [](Profile& p) { p.video.views = Views::IN_2D; });
  std::vector<Profile> stereo = *Parse(rule);
  stereo.front().video.views = Views::IN_3D;
  edit("in 2D or in 3D again, whichever", Serialize(stereo), 8, {{"66989", 0}}, 2,
       [](Profile& p) { p.video.views = Views::UNSPECIFIED; });
  edit("the value of a setting", rule, 9, {{setting, 0}, {setting, 2}}, -1,
       [](Profile& p) { p.sets.front().value = 2; });
  edit("the only setting stays", rule, 9, {{setting, 1}}, -1, nothing);
  Need(notices == std::vector<std::string>{"60659"}, "and why it stays is said");

  std::vector<Profile> two = *Parse(rule);
  two.push_back(Parse(Rule("Second", 2))->front());
  Begin();
  store->text = Serialize(two);
  Run({{"60570", 1}, {"Second", 11}});
  std::swap(two[0], two[1]);
  Need(store->text == Serialize(two) && store->writes == 1 && menus.at(2).front() == "60577 Second",
       "a rule moves up and stays open");

  // Each list opens again where it was left, and never on "Remove" by itself
  using Opened = std::vector<std::pair<std::string, int>>;
  Need(focused == Opened{{"60570", 0}, {"Second", 0}, {"Second", 0}, {"60570", 0}},
       "at the top the rule opens on its first row, and the list on the rule");
  two.push_back(Parse(Rule("Third", 2))->front());
  Begin();
  store->text = Serialize(two);
  Run({{"60570", 2}, {"Third", 4}, {"65830", 3}, {"Third", 5}, {"65831", -1}, {"Third", 11}});
  Need(focused == Opened{{"60570", 0}, {"Third", 0}, {"65830", 0}, {"Third", 4}, {"65831", 0}, {"Third", 5},
                         {"Third", 11}, {"60570", 1}},
       "a rule opens again on the row just used, changed or not, and the list on that rule");
}

void BeginPeaks()
{
  Begin();
  store->ShowBrightness();
  store->numbers[0]->value = 40;
  store->numbers[1]->value = 700;
  store->numbers[2]->value = 4000;
}

void TestPeaks()
{
  using KODI::WINDOWING::GBM::Cm40Peak;
  const auto values = []
  {
    std::array<int, 6> result{};
    for (size_t i = 0; i < result.size(); ++i)
      result[i] = store->GetInt(store->levels[i].id);
    return result;
  };
  Begin();
  store->ShowBrightness();
  RunCopy({});
  Need(menus.empty() && notices == std::vector<std::string>{"66633"}, "say so when every saved peak is equal");
  BeginPeaks();
  Run({});
  Need(menus.size() == 1 && menus.front().size() == 4, "the editor of the profiles does not hold the copy");

  // Exercise every value on each directed edge. The stored number must never be a PQ code.
  const std::string first = Rule("First");
  const std::array names{"LLDV", "CMv4", "HDR10"};
  for (int i = 0; i < 3; ++i)
  {
    for (int j = 0; j < 3; ++j)
    {
      if (i == j)
        continue;
      unsigned int count = 0, lastPq = 0;
      for (int n = 0; n < 397; ++n)
      {
        BeginPeaks();
        const int nits = 40 + n * 10;
        for (int k = 0; k < 3; ++k)
          store->numbers[(i + k) % 3]->value = 40 + ((n + k) % 397) * 10;
        auto expected = values();
        expected[j] = nits;
        RunCopy({{"60806", i}, {"60807", j - (j > i)}, {"confirm", 1}});
        const unsigned int pq = Cm40Peak(0, true, nits);
        if (values() == expected && !store->writes && store->text == first && store->copies == 1 &&
            questions.size() == 1 && notices.empty() && menus.at(0).size() == 3 &&
            menus.at(1).size() == 2 && pq > lastPq && pq <= 4095)
          ++count;
        lastPq = pq;
      }
      Need(count == 397, std::string("all 397 steps from ") + names[i] + " to " + names[j]);
    }
  }

  BeginPeaks();
  const auto original = values();
  RunCopy({{"60806", 0}, {"60807", 1}, {"confirm", -1}});
  Need(questions == std::vector<std::string>{"60808 59823 / 64553 4000 cd/m² 40 cd/m²"} &&
           values() == original && !store->copies,
       "confirm the affected HDR10 output and both levels, Back makes no change");
  BeginPeaks();
  RunCopy({{"60806", 1}, {"60807", 0}, {"confirm", 0}});
  Need(values() == original && !store->copies, "Cancel makes no change");
  BeginPeaks();
  RunCopy({{"60806", -1}});
  Need(!store->copies && questions.empty(), "Back from the source list");
  BeginPeaks();
  RunCopy({{"60806", 2}, {"60807", -1}});
  Need(!store->copies && questions.empty(), "Back from the destination list");
  BeginPeaks();
  store->numbers[1]->value = 40;
  RunCopy({{"60806", 0}, {"60807", 0}, {"confirm", 1}});
  Need(menus.at(1).size() == 1 && store->copies == 1 && store->numbers[2]->value == 40,
       "omit equal destinations without shifting the selected setting");

  const auto exclude = [&](const std::string& reason, auto change)
  {
    BeginPeaks();
    change(store->numbers[1]);
    RunCopy({{"60806", -1}});
    Need(menus.at(0).size() == 2 && menus[0][0].ends_with("(40 cd/m²)") &&
             menus[0][1].ends_with("(4000 cd/m²)"), "exclude " + reason);
  };
  exclude("an absent setting", [](auto& p) { p.reset(); });
  exclude("a hidden setting", [](auto& p) { p->visible = false; });
  exclude("an unavailable setting", [](auto& p) { p->available = false; });
  exclude("an alias", [](auto& p) { p->key = store->levels[3].id; });
  exclude("a different type", [](auto& p) { p->type = SettingType::Boolean; });
  exclude("a different step", [](auto& p) { p->step = 1; });
  exclude("a different range", [](auto& p) { p->low = 10; });
  exclude("an off-step value", [](auto& p) { p->value = 701; });
  exclude("an out-of-range value", [](auto& p) { p->value = 4010; });

  BeginPeaks();
  for (int i = 3; i < 6; ++i)
  {
    store->numbers[i]->low = 40;
    store->numbers[i]->high = 4000;
    store->numbers[i]->step = 10;
    store->numbers[i]->value = 500;
  }
  RunCopy({{"60806", -1}});
  Need(menus.at(0).size() == 3, "never offer metadata, SDR white or GUI white even on the same scale");

  BeginPeaks();
  RunCopy({{"60806", 0}, {"60807", 0, [] { store->numbers[0]->value = 60; }}});
  Need(!store->copies && questions.empty() && store->numbers[0]->value == 60,
       "discard a stale source before confirmation");
  for (int at : {0, 1})
  {
    BeginPeaks();
    RunCopy({{"60806", 0}, {"60807", 0},
         {"confirm", 1, [&] { store->numbers[at]->value = 620; }}});
    Need(!store->copies && notices == std::vector<std::string>{"60653"} &&
             store->numbers[at]->value == 620, at == 0 ? "source changed" : "destination changed");
  }
  for (bool same : {false, true})
  {
    BeginPeaks();
    RunCopy({{"60806", 0}, {"60807", 0}, {"confirm", 1, [&] { Change(same); }}});
    Need(!late && !store->copies && values() == original && store->text == Rule("Second", 2),
         same ? "do not copy after the same path is reopened" : "do not copy into another account");
  }
  for (bool silent : {false, true})
  {
    BeginPeaks();
    store->veto = !silent;
    store->ignore = silent;
    RunCopy({{"60806", 0}, {"60807", 0}, {"confirm", 1}});
    Need(store->copies == 1 && notices == std::vector<std::string>{"60653"} && values() == original,
         silent ? "detect an unchanged readback" : "report a rejected setting");
  }
  BeginPeaks();
  Run({{"60570", 2}, {"folder", 1}});
  const std::string path = folder + "/" + FILES::DefaultName(2026, 1, 2);
  Need(FILES::ReadLocal(path).bytes == first + "\n", "display settings stay out of exported profiles");
  fs::remove(path);
}

// A mode turned on whose peak nobody set: the one of another mode is offered (OfferPeak())
void TestOffer()
{
  const std::array ons{CSettings::SETTING_VIDEOSCREEN_HADESDVLLMANUAL, CSettings::SETTING_VIDEOSCREEN_HADESDVCM40MANUAL,
                       CSettings::SETTING_VIDEOSCREEN_HADESDVHDR10MAP};
  const auto turn = [](int mode, bool on)
  {
    if (mode == 2)
      store->map->value = on;
    else
      (mode ? store->v40 : store->lowLatency)->on = on;
  };
  // 0: as the setting comes
  const auto begin = [&](std::array<int, 3> peaks, std::array<bool, 3> used)
  {
    Begin();
    store->ShowBrightness();
    store->lowLatency = std::make_shared<CSettingBool>();
    store->v40 = std::make_shared<CSettingBool>();
    store->lowLatency->type = store->v40->type = SettingType::Boolean;
    store->map = std::make_shared<CSettingInt>();
    for (int i = 0; i < 3; ++i)
    {
      turn(i, used[i]);
      store->numbers[i]->chosen = peaks[i] != 0;
      if (peaks[i])
        store->numbers[i]->value = peaks[i];
    }
  };
  const auto peak = [](int i) { return store->numbers[i]->value; };
  const auto offer = [&](int mode, std::deque<Answer> answers)
  {
    steps = std::move(answers);
    OfferPeakFor(ons[mode]);
    steps.clear(); // (each check says how many questions there were)
    if (wrong)
      throw std::runtime_error("Unexpected questions");
  };
  const std::array names{"60808 setting 1000 cd/m² 700 cd/m²", "60808 setting 1000 cd/m² 700 cd/m²",
                         "60808 59823 / 64553 1000 cd/m² 700 cd/m²"};
  for (int mode = 0; mode < 3; ++mode)
    for (int from = 0; from < 3; ++from)
    {
      if (mode == from)
        continue;
      for (const bool inUse : {false, true})
      {
        std::array<int, 3> peaks{};
        std::array<bool, 3> used{};
        peaks[from] = 700;
        used[from] = inUse;
        used[mode] = true;
        begin(peaks, used);
        offer(mode, {{"confirm", 1}});
        Need(peak(mode) == 700 && peak(from) == 700 && peak(3 - mode - from) == 1000 && store->copies == 1 &&
                 menus.empty() && notices.empty() && questions.size() == 1 && questions[0].ends_with("700 cd/m²") &&
                 questions[0].starts_with(mode == 2 ? names[2] : "60808"),
             "offer the peak of mode " + std::to_string(from) + " to mode " + std::to_string(mode) +
                 (inUse ? ", in use" : ", off"));
        begin(peaks, used);
        offer(mode, {{"confirm", 0}});
        begin(peaks, used);
        offer(mode, {{"confirm", -1}});
        Need(peak(mode) == 1000 && !store->copies, "No and Back leave it");
        turn(mode, false);
        questions.clear();
        offer(mode, {});
        Need(questions.empty(), "nothing is asked as a mode is turned off");
      }
    }
  begin({}, {true, true, true});
  offer(0, {});
  Need(questions.empty(), "no peak was ever set: nothing to offer");
  begin({1000, 700, 0}, {true, true, false});
  offer(0, {});
  Need(questions.empty() && peak(0) == 1000, "a peak set by hand is never asked about, also the one it comes with");
  begin({0, 700, 600}, {true, false, false});
  offer(0, {});
  Need(questions.empty(), "two that differ do not say which one is right");
  begin({0, 700, 600}, {true, true, true});
  offer(0, {});
  Need(questions.empty(), "nor two in use");
  begin({0, 700, 700}, {true, false, false});
  offer(0, {{"confirm", 1}});
  Need(peak(0) == 700, "two that agree do");
  begin({0, 700, 600}, {true, false, true});
  offer(0, {{"confirm", 1}});
  Need(peak(0) == 600, "the mode in use goes before the one that is off");
  begin({0, 1000, 0}, {true, true, false});
  offer(0, {});
  Need(questions.empty(), "the same number is not asked about");
  begin({0, 700, 0}, {true, true, false});
  store->numbers[1]->visible = false;
  offer(0, {});
  Need(questions.empty(), "a peak that this display does not show is not offered");
  begin({0, 700, 0}, {true, true, false});
  offer(0, {{"confirm", 1, [] { store->numbers[0]->value = 620; }}});
  Need(peak(0) == 620 && !store->copies && notices == std::vector<std::string>{"60653"},
       "changed while it was asked: it stays, and that is said");
  for (const bool same : {false, true})
  {
    begin({0, 700, 0}, {true, true, false});
    offer(0, {{"confirm", 1, [&] { Change(same); }}});
    Need(!late && !store->copies, same ? "no offer after the same path is reopened" : "no offer into another account");
  }
  begin({0, 700, 0}, {true, true, false});
  OfferPeakFor("videoscreen.hadesguiwhite");
  Need(questions.empty(), "any other setting asks nothing");
}
} // namespace
} // namespace
} // namespace KODI::SETTINGS::PROFILES

int main()
{
  using namespace KODI::SETTINGS::PROFILES;
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const char* tmp = std::getenv("TMPDIR");
  if (!tmp || *tmp != '/')
    return 2;
  folder = std::string(tmp) + "/profile-editor-XXXXXX";
  if (!mkdtemp(folder.data()))
    return 2;
  firstDir = folder + "/one/";
  secondDir = folder + "/two/";
  fs::create_directory(firstDir);
  fs::create_directory(secondDir);
  input = folder + "/import.txt";
  TestEditor();
  TestConditions();
  TestPeaks();
  TestOffer();
  fs::remove(firstDir);
  fs::remove(secondDir);
  fs::remove(folder);
  if (failures)
    std::printf("NOT ALL PASSED: %d of %d failed\n", failures, checks);
  else
    std::printf("ALL PASSED: %d of %d\n", checks, checks);
  return failures ? 1 : 0;
}
