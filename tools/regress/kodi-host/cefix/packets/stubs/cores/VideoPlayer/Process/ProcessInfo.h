// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades

#pragma once
class CProcessInfo
{
public:
  virtual ~CProcessInfo() = default;
  virtual bool WantsRawPassthrough() { return false; }
};
