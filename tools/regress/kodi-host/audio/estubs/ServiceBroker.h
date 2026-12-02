// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
#include <memory>
class CSettingsComponent;
class CDataCacheCore;
class CWinSystemBase;
class IAE;
class CServiceBroker
{
public:
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent();
  static CDataCacheCore& GetDataCacheCore();
  static CWinSystemBase* GetWinSystem();
  static IAE* GetActiveAE();
};
