// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades

#pragma once
#include "settings/SettingsComponent.h"
#include "cores/DataCacheCore.h"
class CServiceBroker
{
public:
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent()
  {
    static auto c = std::make_shared<CSettingsComponent>();
    return c;
  }
  static CDataCacheCore& GetDataCacheCore()
  {
    static CDataCacheCore c;
    return c;
  }
};
