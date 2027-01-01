/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <memory>
#include <string>

class CSettingsComponent;

//! the text #21602 of the interface
struct CLocalizeStrings
{
  std::string Get(unsigned int) const { return "External"; }
};
struct CResourcesComponent
{
  CLocalizeStrings GetLocalizeStrings() const { return {}; }
};
class CServiceBroker
{
public:
  static CResourcesComponent GetResourcesComponent() { return {}; }
  static std::shared_ptr<CSettingsComponent> GetSettingsComponent() { return {}; }
};
