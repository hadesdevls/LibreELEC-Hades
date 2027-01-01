// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// light_bar_test.cpp (3.1): the light on the front of a Steam Machine (platform/linux/LightBar.{h,cpp} as they are,
// without their includes of Kodi), on a folder that stands for the LED of the kernel:
//  - what is written with each value of the setting, in the menus and while a video plays, and how bright;
//  - nothing written twice, nothing at all where the PC has no such light or where it is left to the PC from the start,
//    and the light given back when it is left to it later;
//  - a change of the settings during a video, a write that fails (said once, and tried again), and what a player says
//    after Kodi let go of it;
//  - the source: where a video begins and ends, the options of settings.xml, the group shown only where there is one.
// Prints FAIL lines, then "LIGHT-BAR PASSED|FAILED: <n> checks, <n> failed".
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <string>

// ---- what they use of Kodi
using CCriticalSection = std::recursive_mutex;
class CSetting
{
};
class ISettingCallback
{
public:
  virtual ~ISettingCallback() = default;
  virtual void OnSettingChanged(const std::shared_ptr<const CSetting>&) {}
};
enum
{
  LOGERROR
};
int errors = 0;
struct CLog
{
  template<typename... A>
  static void Log(int, const char*, A&&...)
  {
    ++errors;
  }
};
struct Manager
{
  std::map<ISettingCallback*, std::set<std::string>> of;
  void RegisterCallback(ISettingCallback* who, const std::set<std::string>& what) { of[who] = what; }
  void UnregisterCallback(ISettingCallback* who) { of.erase(who); }
};
struct CSettings
{
  static constexpr auto SETTING_VIDEOSCREEN_HADESLIGHTBAR = "videoscreen.hadeslightbar";
  static constexpr auto SETTING_VIDEOSCREEN_HADESLIGHTBARLEVEL = "videoscreen.hadeslightbarlevel";
  std::map<std::string, int> values{{SETTING_VIDEOSCREEN_HADESLIGHTBAR, 0}, {SETTING_VIDEOSCREEN_HADESLIGHTBARLEVEL, 50}};
  Manager manager;
  int GetInt(const std::string& id) const { return values.at(id); }
  Manager* GetSettingsManager() { return &manager; }
  void Set(const std::string& id, int value)
  {
    values.at(id) = value;
    for (const auto& [who, what] : manager.of)
      if (what.contains(id))
        who->OnSettingChanged(std::make_shared<const CSetting>());
  }
};
struct Component
{
  std::shared_ptr<CSettings> settings = std::make_shared<CSettings>();
  std::shared_ptr<CSettings> GetSettings() { return settings; }
};
struct CServiceBroker
{
  static std::shared_ptr<Component>& GetSettingsComponent()
  {
    static auto component = std::make_shared<Component>();
    return component;
  }
};

#include "LightBar.h"
#include "LightBar.cpp"

namespace
{
int checks = 0, failures = 0;
void check(bool ok, const std::string& what)
{
  ++checks;
  if (!ok)
  {
    ++failures;
    std::printf("FAIL: %s\n", what.c_str());
  }
}
std::string Read(const std::string& path)
{
  std::ifstream in(path);
  std::stringstream s;
  s << in.rdbuf();
  return s.str();
}
std::string folder;
void Empty()
{
  std::ofstream(folder + "/brightness", std::ios::trunc);
  std::ofstream(folder + "/device/give_back", std::ios::trunc);
}
// what was written since the last time: the light, and what gives it back
void said(const std::string& light, const std::string& back, const std::string& what)
{
  const std::string l = Read(folder + "/brightness"), b = Read(folder + "/device/give_back");
  check(l == light && b == back, what + ": \"" + l + "\" and \"" + b + "\", must be \"" + light + "\" and \"" + back + "\"");
  Empty();
}
} // namespace

int main(int, char** argv)
{
  using namespace LIGHTBAR;
  const std::string tree = argv[1];
  folder = std::string(argv[2]) + "/led";
  std::filesystem::remove_all(folder);
  CSettings& settings = *CServiceBroker::GetSettingsComponent()->GetSettings();
  constexpr auto BAR = CSettings::SETTING_VIDEOSCREEN_HADESLIGHTBAR, LEVEL = CSettings::SETTING_VIDEOSCREEN_HADESLIGHTBARLEVEL;

  // how bright
  for (const bool video : {false, true})
  {
    check(Level(Mode::OF_THE_PC, 50, video) == LEAVE, "left to the PC");
    check(Level(Mode::OFF, 100, video) == 0, "always off");
    check(Level(Mode::ON, 100, video) == 255, "always on, all of it");
    check(Level(Mode::ON, 50, video) == 55, "always on, the half that the eye sees");
    check(Level(Mode::NOT_IN_VIDEOS, 50, video) == (video ? 0 : 55), "off during videos");
  }
  for (int percent = 20, before = Level(Mode::ON, 10, false); percent <= 100; percent += 10)
  {
    const int now = Level(Mode::ON, percent, false);
    check(now > before && before >= 1, "each step of the slider is brighter: " + std::to_string(percent) + " %");
    before = now;
  }
  check(Level(Mode::ON, 0, false) == 1 && Level(Mode::ON, 500, false) == 255, "a value that the slider does not have");

  // a PC without it
  {
    CLightBar none(folder);
    check(!CLightBar::Exists(folder) && settings.manager.of.empty(), "no such light: nothing asked for");
    Playing(true);
    Playing(false);
    check(!std::filesystem::exists(folder) && errors == 0, "no such light: nothing written, nothing said");
  }

  std::filesystem::create_directories(folder + "/device");
  Empty();
  check(CLightBar::Exists(folder), "the light is there");
  {
    CLightBar bar(folder);
    said("55", "", "Kodi starts");
    Playing(false);
    said("", "", "a song: nothing to say");
    Playing(true);
    said("0", "", "a video begins");
    Playing(true);
    said("", "", "the next one of a list");
    settings.Set(LEVEL, 100);
    said("", "", "brighter during a video: it stays off");
    settings.Set(BAR, 1);
    said("255", "", "always on, set during a video");
    settings.Set(BAR, 0);
    said("0", "", "off during videos again");
    Playing(false);
    said("255", "", "the video ends");
    settings.Set(LEVEL, 10);
    said("2", "", "the least of the slider");
    settings.Set(BAR, 2);
    said("0", "", "always off");
    Playing(true);
    Playing(false);
    said("", "", "always off, and a video");
    settings.Set(BAR, 3);
    said("", "1", "left to the PC: given back");
    Playing(true);
    Playing(false);
    settings.Set(LEVEL, 50);
    said("", "", "left to the PC: nothing more is said to it");
    settings.Set(BAR, 1);
    said("55", "", "taken again");

    // a write that fails: said once, and tried again with what comes next
    std::filesystem::remove(folder + "/brightness");
    settings.Set(BAR, 2);
    settings.Set(LEVEL, 60);
    check(errors == 1, "a light that does not answer is said once: " + std::to_string(errors));
    Empty();
    Playing(false);
    said("0", "", "it answers again");
  }
  check(settings.manager.of.empty(), "nothing asked for any more");
  Playing(true);
  said("", "", "a player that ends after Kodi let go of the light");

  // left to the PC from the start
  settings.values.at(BAR) = 3;
  {
    CLightBar bar(folder);
    Playing(true);
    said("", "", "left to the PC from the start: not touched");
  }

  // the source
  const auto count = [&](const std::string& file, const std::string& what)
  {
    const std::string s = Read(tree + "/" + file);
    int n = 0;
    for (size_t at = 0; (at = s.find(what, at)) != std::string::npos; at += what.size())
      ++n;
    return n;
  };
  const std::string player = Read(tree + "/xbmc/application/ApplicationPlayer.cpp");
  const size_t closes = player.find("void CApplicationPlayer::ClosePlayer()");
  const size_t says = player.find("LIGHTBAR::Playing(false);");
  check(closes < says && says < player.find("ResetPlayer(true);", closes), "the player closes: the light of the menus");
  const std::string messages = Read(tree + "/xbmc/application/ApplicationMessageHandling.cpp");
  const size_t started = messages.find("case GUI_MSG_PLAYBACK_AVSTARTED:");
  const size_t video = messages.find("LIGHTBAR::Playing(m_app.GetComponent<CApplicationPlayer>()->IsPlayingVideo());");
  check(started < video && video < messages.find("case GUI_MSG_", started + 10), "what plays has begun: a video, or not");
  const char* const settings_xml = "system/settings/settings.xml";
  for (const char* option : {"<option label=\"66056\">0</option>", "<option label=\"66057\">1</option>",
                             "<option label=\"66058\">2</option>", "<option label=\"66059\">3</option>",
                             "<group id=\"14\" label=\"66054\">\n        <requirement>HAS_LIGHT_BAR</requirement>\n"})
    check(count(settings_xml, option) == 1, std::string("settings.xml: ") + option);
  check(count("xbmc/settings/SettingConditions.cpp",
              "  if (LIGHTBAR::CLightBar::Exists())\n    m_simpleConditions.emplace(\"has_light_bar\");\n") == 1,
        "what the group requires is there only with a light");
  check(count("xbmc/ServiceManager.cpp", "m_lightBar = std::make_unique<LIGHTBAR::CLightBar>();") == 1 &&
            count("xbmc/ServiceManager.cpp", "m_lightBar.reset();") == 1, "made and let go of with the services");

  std::printf("LIGHT-BAR %s: %d checks, %d failed\n", failures ? "FAILED" : "PASSED", checks, failures);
  return failures ? 1 : 0;
}
