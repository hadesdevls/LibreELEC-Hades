/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "../addons/Skin.h"
#include "../host_stubs.h"

class CGUIComponent
{
public:
  std::shared_ptr<ADDON::CSkinInfo> GetSkinInfo() const { return m_skin; }
  std::shared_ptr<ADDON::CSkinInfo> m_skin;
};
