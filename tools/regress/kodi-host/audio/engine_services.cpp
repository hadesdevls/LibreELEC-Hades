// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#include "ServiceBroker.h"
#include "cores/AudioEngine/Engines/ActiveAE/ActiveAESettings.h"
#include "cores/DataCacheCore.h"
#include "filesystem/File.h"
#include "hostcounter.h"
#include "settings/SettingsComponent.h"
#include "utils/log.h"
#include "windowing/WinSystem.h"

#include <chrono>

std::shared_ptr<CSettingsComponent> CServiceBroker::GetSettingsComponent()
{
  static auto c = std::make_shared<CSettingsComponent>();
  return c;
}
CDataCacheCore& CServiceBroker::GetDataCacheCore()
{
  static CDataCacheCore c;
  return c;
}
CWinSystemBase* CServiceBroker::GetWinSystem()
{
  static CWinSystemBase w;
  return &w;
}
int64_t CurrentHostCounter(void)
{
  TestLogStop::NextTime();
  const int64_t now = std::chrono::steady_clock::now().time_since_epoch().count();
  HostCounterStop::Read();
  return now;
}
int64_t CurrentHostFrequency(void)
{
  return 1000000000;
}

namespace ActiveAE
{
CActiveAESettings::CActiveAESettings(CActiveAE& ae) : m_audioEngine(ae)
{
}
CActiveAESettings::~CActiveAESettings() = default;
void CActiveAESettings::OnSettingChanged(const std::shared_ptr<const CSetting>&)
{
}
// (set by a test that needs what the engine puts in the settings by itself to stay there; none by default)
bool g_testAutomaticOutputs = false;
void CActiveAESettings::SetAutomaticOutput(const std::string& id, const std::string& automaticId, const std::string& device)
{
  if (!g_testAutomaticOutputs)
    return;
  const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  settings->SetString(automaticId, device);
  settings->SetString(id, device);
}
void CActiveAESettings::SetChosenOutput(bool passthrough, const std::string& device, const std::string& remembered)
{
  const auto settings = CServiceBroker::GetSettingsComponent()->GetSettings();
  settings->SetString(passthrough ? CSettings::SETTING_AUDIOOUTPUT_HADESAUTOPASSTHROUGHDEVICE
                                  : CSettings::SETTING_AUDIOOUTPUT_HADESAUTODEVICE, "");
  settings->SetString(passthrough ? CSettings::SETTING_AUDIOOUTPUT_HADESPASSTHROUGHDISPLAY
                                  : CSettings::SETTING_AUDIOOUTPUT_HADESDEVICEDISPLAY, remembered);
  settings->SetString(passthrough ? CSettings::SETTING_AUDIOOUTPUT_PASSTHROUGHDEVICE
                                  : CSettings::SETTING_AUDIOOUTPUT_AUDIODEVICE, device);
}
} // namespace ActiveAE

#include "cores/FFmpeg.h"
// (set by a test that needs the engine through it; none by default)
IAE* g_testActiveAE = nullptr;
IAE* CServiceBroker::GetActiveAE()
{
  return g_testActiveAE;
}
std::string FFMPEG_HELP_TOOLS::FFMpegErrorToString(int err)
{
  return std::to_string(err);
}
