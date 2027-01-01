/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <memory>
#include <string>

//! never there: CServiceBroker::GetSettingsComponent() of these stubs gives none
struct CAdvancedSettings
{
  struct
  {
    std::string type;
  } m_databaseMusic, m_databaseVideo;
};
class CSettingsComponent
{
public:
  std::shared_ptr<CAdvancedSettings> GetAdvancedSettings() const { return {}; }
};
