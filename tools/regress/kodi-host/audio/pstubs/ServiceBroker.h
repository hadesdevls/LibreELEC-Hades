// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the music player: the services of estubs/ServiceBroker.h, and those that PAPlayer asks for
// (engine_paplayer.cpp)
#include <memory>
class CSettingsComponent;
class CDataCacheCore;
class CWinSystemBase;
class IAE;
class CJobManager;
namespace KODI::MESSAGING
{
class CApplicationMessenger;
}
class CServiceBroker
{
public:
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent();
  static CDataCacheCore& GetDataCacheCore();
  static CWinSystemBase* GetWinSystem();
  static IAE* GetActiveAE();
  static std::shared_ptr<CJobManager> GetJobManager();
  static std::shared_ptr<KODI::MESSAGING::CApplicationMessenger> GetAppMessenger();
};
