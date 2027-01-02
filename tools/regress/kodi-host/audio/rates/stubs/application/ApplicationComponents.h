// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
#pragma once
#include <memory>
class CApplicationComponents
{
public:
  template<class T>
  std::shared_ptr<T> GetComponent()
  {
    return std::make_shared<T>();
  }
};
