// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades

#pragma once
#include "settings/Settings.h"
#include <memory>
class CSettingsComponent
{
public:
  std::shared_ptr<CSettings> GetSettings() { return m_settings; }
private:
  std::shared_ptr<CSettings> m_settings = std::make_shared<CSettings>();
};
