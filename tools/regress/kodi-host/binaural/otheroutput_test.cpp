/*
 *  Copyright (C) 2027 LibreELEC Hades
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The headphones of the headphone mode as the audio output of the settings changes: another output may be a set of
 * speakers, and they are off there; the same one under another name, or the one that "Default" stood for, is not
 * another. otheroutput.inc is that code of Kodi (otheroutput_gen.py); the rest of Kodi is what is here.
 */
#include <algorithm>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#define LOGINFO 1

namespace
{
int g_checks = 0, g_failed = 0;
void Check(const char* what, bool ok)
{
  ++g_checks;
  g_failed += ok ? 0 : 1;
  std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
}
} // namespace

struct CLog
{
  template<typename... T>
  static void Log(T&&...)
  {
  }
};
struct StringUtils
{
  static bool EqualsNoCase(const std::string& a, const std::string& b)
  {
    return std::ranges::equal(a, b, {}, tolower, tolower);
  }
};
using CCriticalSection = std::recursive_mutex;

struct CSetting
{
  explicit CSetting(std::string name) : id(std::move(name)) {}
  virtual ~CSetting() = default;
  const std::string& GetId() const { return id; }
  std::string id;
};
struct CSettingString : CSetting
{
  using CSetting::CSetting;
  std::string GetValue() const { return value; }
  std::string value;
};
struct CSettingBool : CSetting
{
  using CSetting::CSetting;
  bool GetValue() const { return value; }
  bool value{false};
};

struct CSettings
{
  static constexpr auto SETTING_AUDIOOUTPUT_AUDIODEVICE = "audiodevice";
  static constexpr auto SETTING_AUDIOOUTPUT_PASSTHROUGHDEVICE = "passthroughdevice";
  static constexpr auto SETTING_AUDIOOUTPUT_HADESAUTODEVICE = "hadesautodevice";
  static constexpr auto SETTING_AUDIOOUTPUT_HADESAUTOPASSTHROUGHDEVICE = "hadesautopassthroughdevice";
  static constexpr auto SETTING_AUDIOOUTPUT_HADESBINAURAL = "hadesbinaural";
  static constexpr auto SETTING_AUDIOOUTPUT_HADESLIGHTFORSOUND = "hadeslightforsound";

  std::string GetString(const std::string& id) { return String(id)->value; }
  bool GetBool(const std::string& id) { return Bool(id)->value; }
  void SetString(const std::string& id, const std::string& value)
  {
    const auto setting = String(id);
    if (std::exchange(setting->value, value) != value && changed)
      changed(setting);
  }
  void SetBool(const std::string& id, bool value)
  {
    const auto setting = Bool(id);
    if (std::exchange(setting->value, value) != value && changed)
      changed(setting);
  }
  void Save() {}

  std::shared_ptr<CSettingString> String(const std::string& id)
  {
    auto& setting = strings[id];
    return setting ? setting : setting = std::make_shared<CSettingString>(id);
  }
  std::shared_ptr<CSettingBool> Bool(const std::string& id)
  {
    auto& setting = bools[id];
    return setting ? setting : setting = std::make_shared<CSettingBool>(id);
  }
  std::map<std::string, std::shared_ptr<CSettingString>> strings;
  std::map<std::string, std::shared_ptr<CSettingBool>> bools;
  std::function<void(const std::shared_ptr<const CSetting>&)> changed;
};
struct CServiceBroker
{
  static CServiceBroker* GetSettingsComponent()
  {
    static CServiceBroker broker;
    return &broker;
  }
  std::shared_ptr<CSettings> GetSettings() { return settings; }
  std::shared_ptr<CSettings> settings;
};

namespace KODI::UTILS
{
struct CSoundDisplays
{
  static void Forget(bool) {}
};
struct CSoundOutputsInUse
{
  static void Touch() {}
};
} // namespace KODI::UTILS
namespace AE::EARS
{
struct InUse
{
  static InUse& Get()
  {
    static InUse one;
    return one;
  }
  void Prepare() {}
};
using RoomInUse = InUse;
} // namespace AE::EARS

namespace AE
{
struct AESinkDevice
{
  std::string driver;
  std::string name;
  std::string friendlyName;
};
struct AESinkRegEntry
{
  std::string sinkName;
};
struct CAESinkFactory
{
  static AESinkDevice ParseDevice(const std::string& device);
  static inline const std::map<std::string, AESinkRegEntry> m_AESinkRegEntry{{"ALSA", {"ALSA"}}};
};
} // namespace AE

namespace ActiveAE
{
using AE::AESinkDevice;
using AE::CAESinkFactory;
struct CActiveAESink
{
  std::string FallbackOutput(bool) const { return first; }
  std::string first;
};
struct CActiveAE
{
  std::string KeyOfOutput(const std::string& device) const;
  void UserChoseOutput(bool) { ++chosen; }
  void OnSettingsChange() {}
  CActiveAESink m_sink;
  int chosen{0};
};
class CActiveAESettings
{
public:
  CActiveAESettings(CActiveAE& ae, std::string output) : m_audioEngine(ae), m_audioOutput(std::move(output))
  {
    m_instance = this;
  }
  void OnSettingChanged(const std::shared_ptr<const CSetting>& setting);
  static void SetAutomaticOutput(const std::string& id, const std::string& automaticId, const std::string& device);

private:
  CActiveAE& m_audioEngine;
  CCriticalSection m_cs;
  std::string m_audioOutput;
  static CActiveAESettings* m_instance;
};
CActiveAESettings* CActiveAESettings::m_instance = nullptr;
} // namespace ActiveAE

using AE::AESinkDevice;
using AE::CAESinkFactory;
#include "otheroutput.inc"

namespace
{
constexpr auto ANALOG = "ALSA:sysdefault:CARD=PCH|HDA Intel PCH, Analog";
constexpr auto ANALOG_AGAIN = "ALSA:sysdefault:CARD=PCH|HDA Intel PCH, Analog #1";
constexpr auto TV = "ALSA:hdmi:CARD=PCH,DEV=0|HDA Intel PCH, LG TV";

enum class By
{
  USER,
  LIST, //!< the list of the settings (SettingOptionsAudioDevicesFillerGeneral())
  ENGINE
};
// Whether the headphones are still on after the setting went from one value to the other
bool StayOn(const char* before, const char* after, By by, const char* first, int* chosen = nullptr)
{
  auto& settings = CServiceBroker::GetSettingsComponent()->settings;
  settings = std::make_shared<CSettings>();
  settings->String(CSettings::SETTING_AUDIOOUTPUT_AUDIODEVICE)->value = before;
  settings->Bool(CSettings::SETTING_AUDIOOUTPUT_HADESBINAURAL)->value = true;
  ActiveAE::CActiveAE engine;
  engine.m_sink.first = first;
  ActiveAE::CActiveAESettings changes(engine, before);
  settings->changed = [&changes](const auto& setting)
  {
    if (setting->GetId() != CSettings::SETTING_AUDIOOUTPUT_HADESAUTODEVICE)
      changes.OnSettingChanged(setting);
  };
  if (by == By::ENGINE)
    ActiveAE::CActiveAESettings::SetAutomaticOutput(CSettings::SETTING_AUDIOOUTPUT_AUDIODEVICE,
                                                    CSettings::SETTING_AUDIOOUTPUT_HADESAUTODEVICE, after);
  else
  {
    ActiveAE::t_automatic = {};
    if (by == By::LIST)
      ActiveAE::t_automatic = {CSettings::SETTING_AUDIOOUTPUT_AUDIODEVICE, after, false};
    settings->SetString(CSettings::SETTING_AUDIOOUTPUT_AUDIODEVICE, after);
  }
  settings->changed = {};
  if (chosen)
    *chosen = engine.chosen;
  return settings->GetBool(CSettings::SETTING_AUDIOOUTPUT_HADESBINAURAL);
}
} // namespace

int main()
{
  int chosen = 0;
  Check("the list puts the output of \"Default\" in its place: they stay on",
        StayOn("Default", ANALOG, By::LIST, ANALOG, &chosen));
  Check("... and that is not a choice of the user", chosen == 0);
  Check("the engine does", StayOn("Default", ANALOG, By::ENGINE, ANALOG));
  Check("the user chooses that same one", StayOn("Default", ANALOG, By::USER, ANALOG, &chosen) && chosen == 1);
  Check("the user goes back to \"Default\", which is the same one", StayOn(ANALOG, "Default", By::USER, ANALOG));
  Check("the same one under another name", StayOn(ANALOG, ANALOG_AGAIN, By::ENGINE, ANALOG));
  Check("from \"Default\" to another one: off", !StayOn("Default", TV, By::USER, ANALOG));
  Check("... also where the engine or the list do it", !StayOn("Default", TV, By::ENGINE, ANALOG) &&
                                                            !StayOn("Default", TV, By::LIST, ANALOG));
  Check("from one to another: off", !StayOn(ANALOG, TV, By::USER, ANALOG));
  Check("to \"Default\", which is another one: off", !StayOn(TV, "Default", By::USER, ANALOG));
  Check("from \"Default\" where there was none: off", !StayOn("Default", TV, By::USER, ""));
  std::printf("OTHER OUTPUT %s: %d checks, %d failed\n", g_failed ? "FAILED" : "PASSED", g_checks, g_failed);
  return g_failed ? 1 : 0;
}
