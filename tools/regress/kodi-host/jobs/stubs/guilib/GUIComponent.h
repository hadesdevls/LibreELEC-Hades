// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
#include "guilib/TextureManager.h"
class CGUIComponent
{
public:
  CGUITextureManager& GetTextureManager() { return m_textures; }

private:
  CGUITextureManager m_textures;
};
