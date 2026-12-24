// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
#pragma once

#include "application/ApplicationPlayer.h"

class CApplicationComponents
{
public:
  template<class T>
  T* GetComponent()
  {
    static T component;
    return &component;
  }
};
