/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "guilib/GUIComponent.h"
#include "host_stubs.h"
#include "resources/ResourcesComponent.h"

class CServiceBroker
{
public:
  static CResourcesComponent& GetResourcesComponent();
  static CGUIComponent* GetGUI();
};
