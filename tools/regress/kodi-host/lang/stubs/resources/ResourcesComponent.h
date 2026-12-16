/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "../host_stubs.h"
#include "resources/LocalizeStrings.h"

class CResourcesComponent
{
public:
  CLocalizeStrings& GetLocalizeStrings() { return m_strings; }

private:
  CLocalizeStrings m_strings;
};
