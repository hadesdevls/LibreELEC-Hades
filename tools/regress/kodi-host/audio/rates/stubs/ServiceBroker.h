// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
// That of ../../estubs, with what the test of the rates asks for (HadesRates.cpp)
#pragma once
#include <memory>
class CSettingsComponent;
class CDataCacheCore;
class CWinSystemBase;
class CApplicationComponents;
class CJobManager;
class IAE;
class CServiceBroker
{
public:
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent();
  static CDataCacheCore& GetDataCacheCore();
  static CWinSystemBase* GetWinSystem();
  static IAE* GetActiveAE();
  static CApplicationComponents& GetAppComponents();
  static CJobManager* GetJobManager();
};
