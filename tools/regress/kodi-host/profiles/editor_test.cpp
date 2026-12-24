/*
 *  Copyright (C) 2026 Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "settings/HadesProfilesFile.h"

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
  int result{};
  void Reset() { rows.clear(); }
  void SetHeading(const std::string& name) { title = name; }
  void Add(const std::string& name) { rows.push_back(name); }
  void SetSelected(int) {}
  void Open()
  {
    menus.push_back(rows);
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
DialogResponse ShowYesNoDialogText(const CVariant&, const CVariant& text)
{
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
struct CSetting { SettingType GetType() const { return SettingType::Integer; } };
struct CSettingBool : CSetting { bool GetValue() const { return false; } };
struct TranslatableIntegerSettingOption { int value, label; };
using TranslatableIntegerSettingOptions = std::vector<TranslatableIntegerSettingOption>;
struct CSettingInt : CSetting
{
  int GetValue() const { return 1; }
  int GetMinimum() const { return 0; }
  int GetMaximum() const { return 2; }
  int GetStep() const { return 1; }
  bool CheckValidity(int n) const { return n >= GetMinimum() && n <= GetMaximum(); }
  TranslatableIntegerSettingOptions GetTranslatableOptions() const { return {{0, 0}, {1, 1}, {2, 2}}; }
};

struct CSettings
{
  std::string text;
  int writes{};
  std::function<bool()> beforeSave;
  std::function<void()> afterSave;
  std::shared_ptr<CSetting> GetSetting(const std::string& id) const
  {
    return id == SETTING_TEXT || id == Settings()[0] ? std::make_shared<CSettingInt>() : nullptr;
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
  Run({{"60570", 0}, {"Renamed", 10}, {"confirm", 1}});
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
    check({{"60570", 0}, {"First", 10}, {"confirm", 1}}, "discard a removal");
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
  fs::remove(firstDir);
  fs::remove(secondDir);
  fs::remove(folder);
  if (failures)
    std::printf("NOT ALL PASSED: %d of %d failed\n", failures, checks);
  else
    std::printf("ALL PASSED: %d of %d\n", checks, checks);
  return failures ? 1 : 0;
}
