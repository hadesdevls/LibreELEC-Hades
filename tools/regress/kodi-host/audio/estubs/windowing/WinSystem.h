// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
class IDispResource;
class CWinSystemBase
{
public:
  virtual ~CWinSystemBase() = default;
  virtual void Register(IDispResource*) {}
  virtual void Unregister(IDispResource*) {}
};
