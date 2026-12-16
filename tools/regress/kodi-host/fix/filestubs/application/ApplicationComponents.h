// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// CApplicationComponents for the host test of CFile::Open (fileopen_test.cpp): named by CFile::Copy, not run there
#pragma once

#include <memory>

class CApplicationComponents
{
public:
  template<class T>
  std::shared_ptr<T> GetComponent() const
  {
    return std::make_shared<T>();
  }
};
