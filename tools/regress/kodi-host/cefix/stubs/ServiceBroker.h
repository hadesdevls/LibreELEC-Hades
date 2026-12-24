// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// What AELimiter.cpp asks of the settings, with Kodi's values (AdvancedSettings.h), for the tests of cefix-ae
#pragma once
#include "settings/SettingsComponent.h"
class CServiceBroker
{
public:
  static CSettingsComponent* GetSettingsComponent()
  {
    static CSettingsComponent settings;
    return &settings;
  }
};
