// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CServiceBroker for the host test of CFile::Open (fileopen_test.cpp): the settings of the cache (as netstubs gives
// them) and the application's components that File.cpp names (CFile::Copy, not run there)
#pragma once

#include "application/ApplicationComponents.h"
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
  static CApplicationComponents& GetAppComponents()
  {
    static CApplicationComponents components;
    return components;
  }
};
