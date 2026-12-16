// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CSettingsComponent for the host test of CFileCache with real threads (netcache_test.cpp)
#pragma once

#include "settings/AdvancedSettings.h"
#include "settings/Settings.h"

#include <memory>

class CSettingsComponent
{
public:
  std::shared_ptr<CSettings> GetSettings() { return m_settings; }
  std::shared_ptr<CAdvancedSettings> GetAdvancedSettings() { return m_advanced; }

private:
  std::shared_ptr<CSettings> m_settings = std::make_shared<CSettings>();
  std::shared_ptr<CAdvancedSettings> m_advanced = std::make_shared<CAdvancedSettings>();
};
