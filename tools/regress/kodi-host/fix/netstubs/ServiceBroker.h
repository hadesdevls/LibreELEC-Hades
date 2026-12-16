// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CServiceBroker for the host test of CFileCache with real threads (netcache_test.cpp): the settings of the cache
#pragma once

#include "settings/SettingsComponent.h"

#include <memory>

class CServiceBroker
{
public:
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent()
  {
    static const auto component = std::make_shared<CSettingsComponent>();
    return component;
  }
};
