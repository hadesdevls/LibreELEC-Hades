// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
#include "settings/AdvancedSettings.h"

#include <memory>
class CSettingsComponent
{
public:
  std::shared_ptr<CAdvancedSettings> GetAdvancedSettings() { return m_advanced; }

private:
  std::shared_ptr<CAdvancedSettings> m_advanced = std::make_shared<CAdvancedSettings>();
};
