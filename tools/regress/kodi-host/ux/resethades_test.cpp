// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// "Reset LibreELEC Hades settings" with its own code and lists (reset.inc, made by resethades_gen.py) over
// settings of the test: what each answer puts back, in which order, what the user is told, and what is not touched
// while something plays. And the notices of a change of output and of upscaler where there is nothing to choose.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <format>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

static int g_checks, g_fails;
static void check(bool ok, const std::string& what)
{
  g_checks++;
  if (!ok)
  {
    g_fails++;
    std::printf("FAIL: %s\n", what.c_str());
  }
}

// what happens, in order: "=id" reset, "save", and what is shown
static std::vector<std::string> g_did;
static std::string g_dialog; // the last question or message: its texts by number
static std::string g_custom; // its third button
static std::string g_toast;
static bool g_playing, g_noPlayer, g_saveFails, g_listShown;
static size_t g_questions;

class CSetting
{
public:
  CSetting(std::string id, bool changed) : m_id(std::move(id)), m_changed(changed) {}
  const std::string& GetId() const { return m_id; }
  bool IsDefault() const { return !m_changed; }
  void Reset()
  {
    g_did.push_back("=" + m_id);
    if (!m_stuck)
      m_changed = false;
  }
  std::string m_id;
  bool m_changed;
  bool m_stuck = false;
};
struct CSettings
{
  std::map<std::string, std::shared_ptr<CSetting>> all;
  std::shared_ptr<CSetting> GetSetting(const std::string& id) const
  {
    const auto it = all.find(id);
    return it == all.end() ? nullptr : it->second;
  }
  bool Save()
  {
    g_did.push_back("save");
    return !g_saveFails;
  }
};
static std::shared_ptr<CSettings> g_settings;
struct CSettingsComponent
{
  std::shared_ptr<CSettings> GetSettings() { return g_settings; }
};
struct CStrings
{
  std::string Get(uint32_t id) const
  {
    return "#" + std::to_string(id) + (id == 67508 ? " {0:s}" : "");
  }
};
struct CResources
{
  CStrings strings;
  const CStrings& GetLocalizeStrings() const { return strings; }
};
struct CApplicationPlayer
{
  bool IsPlaying() const { return g_playing; }
};
struct CAppComponents
{
  template<class T>
  std::shared_ptr<T> GetComponent() const
  {
    return g_noPlayer ? nullptr : std::make_shared<T>();
  }
};
struct CServiceBroker
{
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent()
  {
    return std::make_shared<CSettingsComponent>();
  }
  static const CResources& GetResourcesComponent()
  {
    static const CResources resources;
    return resources;
  }
  static const CAppComponents& GetAppComponents()
  {
    static const CAppComponents components;
    return components;
  }
};
struct CGUIUtils
{
  static std::string GetHadesString(uint32_t id, uint32_t)
  {
    return "#" + std::to_string(id) + (id == 63714 || id == 63717 ? " {}" : "");
  }
};
struct StringUtils
{
  template<class... A>
  static std::string Format(const std::string& f, A&&... a)
  {
    return std::vformat(f, std::make_format_args(a...));
  }
};
struct CVariant
{
  CVariant() = default;
  explicit CVariant(std::string t) : text(std::move(t)) {}
  std::string text;
};
enum class DialogResponse : int
{
  CHOICE_CANCELLED = -1,
  CHOICE_NO,
  CHOICE_YES,
  CHOICE_CUSTOM
};
static DialogResponse g_answer;
namespace HELPERS
{
static bool ShowOKDialogText(CVariant heading, CVariant text)
{
  check(heading.text == "#63711", "a message has its heading");
  g_dialog = "ok: " + text.text;
  g_did.push_back("said");
  return true;
}
static DialogResponse ShowYesNoDialogText(CVariant heading, CVariant text)
{
  check(heading.text == "#63711", "a question has its heading");
  g_dialog = text.text;
  g_custom.clear();
  g_questions++;
  return g_answer;
}
static DialogResponse ShowYesNoCustomDialog(CVariant heading, CVariant text, CVariant, CVariant, CVariant custom)
{
  ShowYesNoDialogText(heading, text);
  g_custom = custom.text;
  return g_answer;
}
} // namespace HELPERS
struct CGUIDialogKaiToast
{
  enum Type
  {
    Info
  };
  static void QueueNotification(Type, const std::string& heading, const std::string& text)
  {
    g_toast = heading + ": " + text;
  }
};
enum
{
  LOGINFO,
  LOGWARNING,
  LOGERROR
};
static int g_logged;
struct CLog
{
  template<class... A>
  static void Log(int level, const char*, A&&...)
  {
    g_logged = std::max(g_logged, level);
  }
};
// the look of the skin of Hades, which is not a setting
struct CHadesLook
{
  bool changed = false;
  static CHadesLook& Get()
  {
    static CHadesLook look;
    return look;
  }
  bool IsChanged() const { return changed; }
  void Do(const std::vector<std::string>& what)
  {
    g_did.push_back("look " + what[0]);
    changed = false;
  }
};
struct IntegerSettingOption
{
  std::string label;
  int value;
};
static std::string DVOutputHeading()
{
  return "output";
}

#include "reset.inc"

#include "notice.inc"

static bool isAsked(const std::string& id)
{
  return std::ranges::find(HADES_RESET_ASKED, id) != std::end(HADES_RESET_ASKED);
}
static bool isAtStart(const std::string& id)
{
  return std::ranges::find(HADES_RESET_AT_START, id) != std::end(HADES_RESET_AT_START);
}

// settings changed: all, or those named; and the reset with an answer
static void run(DialogResponse answer, const std::vector<std::string>* changed, const std::string& stuck = "")
{
  g_settings = std::make_shared<CSettings>();
  for (const std::string_view id : HADES_RESET)
    g_settings->all[std::string(id)] = std::make_shared<CSetting>(
        std::string(id), !changed || std::ranges::find(*changed, id) != changed->end());
  g_settings->all["audiooutput.volume"] = std::make_shared<CSetting>("audiooutput.volume", true);
  if (!stuck.empty())
    g_settings->all[stuck]->m_stuck = true;
  g_did.clear();
  g_dialog.clear();
  g_custom.clear();
  g_toast.clear();
  g_questions = 0;
  g_logged = 0;
  g_answer = answer;
  ResetHadesSettings();
}
static size_t resets()
{
  return std::ranges::count_if(g_did, [](const std::string& d) { return d[0] == '='; });
}
static bool left(const std::function<bool(const std::string&)>& of)
{
  return std::ranges::all_of(g_settings->all, [&](const auto& s) { return !of(s.first) || !s.second->IsDefault(); });
}
static bool back(const std::function<bool(const std::string&)>& of)
{
  return std::ranges::all_of(g_settings->all, [&](const auto& s) { return !of(s.first) || s.second->IsDefault(); });
}

int main()
{
  const size_t all = std::size(HADES_RESET), asked = std::size(HADES_RESET_ASKED), start = std::size(HADES_RESET_AT_START);
  const std::string volume = "audiooutput.volume";
  const auto ours = [&](const std::string& id) { return id != volume; };
  const auto look = [&](const std::string& id) { return id != volume && !isAsked(id); };
  const auto home = [&](const std::string& id) { return isAsked(id); };

  // the lists
  for (const std::string_view id : HADES_RESET_ASKED)
  {
    check(std::ranges::count(HADES_RESET, id) == 1, std::string(id) + " is one of those of the reset");
    check(std::ranges::count(HADES_RESET_ASKED, id) == 1, std::string(id) + " is there once");
    check(!isAtStart(std::string(id)), std::string(id) + " is not an option of the start");
  }
  for (const char* id : {"videoscreen.hadesdvhdr10peak", "videoscreen.hadesdvllpeak", "videoscreen.hadesdvllmanual",
                         "videoscreen.hadesdvcm40peak", "videoscreen.hadesdisplaycolours", "videoscreen.hadesfinesdr",
                         "videoscreen.hadesfinehdr", "videoscreen.hadesscreenshape", "videoscreen.hadesedgetop",
                         "videoscreen.hadesprojectorlens", "services.hadesweb"})
    check(isAsked(id), std::string(id) + " is asked for apart");
  for (const char* id : {"videoscreen.hadessharpness", "videoscreen.hadeslut3d", "videoscreen.hadesdvnative",
                         "audiooutput.hadesbinaural", "audiooutput.hadesheadphoneroom", "videoscreen.hadescurve"})
    check(!isAsked(id), std::string(id) + " goes with the picture and the sound");

  // everything changed: what each answer does
  run(DialogResponse::CHOICE_YES, nullptr);
  check(g_dialog == "#63714 " + std::to_string(all - asked) + " #63716 #67501", "the question: " + g_dialog);
  check(g_custom == "#67502", "the third button: " + g_custom);
  check(g_questions == 1, "one question");
  check(back(look) && left(home), "Yes: the picture and the sound go back, the display and the phones stay");
  check(resets() == all - asked, "Yes: nothing else is touched");
  check(!g_settings->all[volume]->IsDefault(), "Yes: a setting of Kodi is not");
  check(g_toast == "#63711: #63717 " + std::to_string(all - asked), "Yes: how many went back: " + g_toast);
  // the options of the start go last, the others saved before each asks whether to restart
  size_t firstStart = g_did.size(), lastOther = 0, saves = 0;
  for (size_t i = 0; i < g_did.size(); i++)
  {
    if (g_did[i] == "save")
      saves++;
    else if (g_did[i][0] == '=' && isAtStart(g_did[i].substr(1)))
      firstStart = std::min(firstStart, i);
    else if (g_did[i][0] == '=')
      lastOther = i;
  }
  check(lastOther < firstStart && firstStart > 0 && g_did[firstStart - 1] == "save",
        "the options of the start go last, after the others are saved");
  check(saves == start + 1 && g_did.back() == "save", "each of them is saved: " + std::to_string(saves));

  run(DialogResponse::CHOICE_CUSTOM, nullptr);
  check(back(ours), "Everything: all go back");
  check(resets() == all && !g_settings->all[volume]->IsDefault(), "Everything: those of Hades only");
  check(g_toast == "#63711: #63717 " + std::to_string(all), "Everything: how many: " + g_toast);
  for (size_t i = 0; i < g_did.size(); i++)
    if (g_did[i][0] == '=' && isAsked(g_did[i].substr(1)))
      lastOther = std::max(lastOther, i);
  check(std::ranges::find(g_did, "=" + std::string(HADES_RESET_AT_START[0])) > g_did.begin() + asked,
        "Everything: the options of the start go last too");

  for (const auto no : {DialogResponse::CHOICE_NO, DialogResponse::CHOICE_CANCELLED})
  {
    run(no, nullptr);
    check(left(ours) && g_did.empty() && g_toast.empty(), "No, or Back: nothing changes");
  }

  // only the picture changed: two answers, and nothing said of the display
  std::vector<std::string> some{"videoscreen.hadessharpness", "audiooutput.hadesdrc"};
  run(DialogResponse::CHOICE_YES, &some);
  check(g_dialog == "#63714 2" && g_custom.empty(), "nothing of the display is changed: " + g_dialog);
  check(resets() == 2 && back(ours), "both go back");
  some = {"videoscreen.hadesdvdce"};
  run(DialogResponse::CHOICE_YES, &some);
  check(g_dialog == "#63714 1 #63716", "an option of the start says so: " + g_dialog);

  // only the display: that is what is asked
  some = {"videoscreen.hadesdvhdr10peak", "services.hadesweb"};
  run(DialogResponse::CHOICE_YES, &some);
  check(g_dialog == "#67503" && g_custom.empty(), "only the display is changed: " + g_dialog);
  check(resets() == 2 && back(ours) && g_toast == "#63711: #63717 2", "Yes: they go back");
  run(DialogResponse::CHOICE_NO, &some);
  check(resets() == 0 && !g_settings->all["services.hadesweb"]->IsDefault(), "No: they stay");

  // nothing changed
  some.clear();
  run(DialogResponse::CHOICE_YES, &some);
  check(g_dialog == "ok: #63715" && g_questions == 0 && resets() == 0, "nothing to reset: " + g_dialog);

  // the look of the skin is one thing more: asked for and counted with the others, put back once, and before the options
  // of the start, that ask whether to restart
  CHadesLook& skin = CHadesLook::Get();
  skin.changed = true;
  run(DialogResponse::CHOICE_YES, nullptr);
  check(g_dialog == "#63714 " + std::to_string(all - asked + 1) + " #63716 #67501", "with the look: " + g_dialog);
  check(!skin.changed && g_did.front() == "look reset" && std::ranges::count(g_did, "look reset") == 1,
        "the look goes back, first");
  check(g_toast == "#63711: #63717 " + std::to_string(all - asked + 1), "... and is counted: " + g_toast);
  skin.changed = true;
  run(DialogResponse::CHOICE_YES, &some);
  check(g_dialog == "#63714 1" && !skin.changed && g_toast == "#63711: #63717 1", "only the look is changed: " + g_dialog);
  std::vector<std::string> screen{"services.hadesweb"};
  skin.changed = true;
  run(DialogResponse::CHOICE_YES, &screen);
  check(g_dialog == "#63714 1 #67501" && g_custom == "#67502" && !skin.changed && resets() == 0,
        "the look and the display: the display is asked for apart: " + g_dialog);
  skin.changed = true;
  run(DialogResponse::CHOICE_NO, nullptr);
  check(skin.changed && g_did.empty(), "No: the look stays");
  g_playing = true;
  run(DialogResponse::CHOICE_YES, nullptr);
  check(skin.changed && g_did.size() == 1, "while something plays the look stays too");
  g_playing = false;
  skin.changed = false;

  // while something plays
  g_playing = true;
  run(DialogResponse::CHOICE_CUSTOM, nullptr);
  check(g_dialog == "ok: #67500" && g_questions == 0, "while something plays it says so: " + g_dialog);
  check(left(ours) && resets() == 0, "... and changes nothing");
  g_playing = false;
  g_noPlayer = true;
  run(DialogResponse::CHOICE_YES, nullptr);
  check(back(look), "no player there");
  g_noPlayer = false;

  // the file of the settings cannot be written
  g_saveFails = true;
  run(DialogResponse::CHOICE_YES, nullptr);
  check(g_dialog == "ok: #67504" && g_toast.empty(), "not saved: it says so, and not that all is well: " + g_dialog);
  check(g_logged == LOGERROR && back(look), "not saved: an error in the log");
  g_saveFails = false;
  // one that does not go back is not counted
  some = {"videoscreen.hadessharpness", "audiooutput.hadesdrc"};
  run(DialogResponse::CHOICE_YES, &some, "audiooutput.hadesdrc");
  check(g_toast == "#63711: #63717 1" && g_logged == LOGWARNING, "one stays away from its default: " + g_toast);

  // the change of output and of upscaler where there is nothing to choose
  g_toast.clear();
  NoOutput({});
  check(g_toast == "output: #67505" && !g_listShown, "no output to choose: " + g_toast);
  NoOutput({{"HDR10", 1}});
  check(g_toast == "output: #67508 HDR10" && !g_listShown, "one output only, by its name: " + g_toast);
  g_toast.clear();
  NoOutput({{"HDR10", 1}, {"Dolby Vision", 2}});
  check(g_toast.empty() && g_listShown, "two outputs: the list");
  g_listShown = false;
  NoUpscaler(false);
  check(g_toast == "#67506: #67507" && !g_listShown, "no video for an upscaler: " + g_toast);
  g_toast.clear();
  NoUpscaler(true);
  check(g_toast.empty() && g_listShown, "a video: the list");

  std::printf("RESET HADES %s: %d checks, %d failed\n", g_fails ? "FAILED" : "PASSED", g_checks, g_fails);
  return g_fails != 0;
}
