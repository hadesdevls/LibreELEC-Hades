// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
#include "windowing/GraphicContext.h"
class CWinSystemBase
{
public:
  CGraphicContext& GetGfxContext() { return m_gfx; }

private:
  CGraphicContext m_gfx;
};
