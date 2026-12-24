// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
#include "settings/AdvancedSettings.h"
class CSettingsComponent
{
public:
  const CAdvancedSettings* GetAdvancedSettings() const { return &m_advanced; }

private:
  CAdvancedSettings m_advanced;
};
