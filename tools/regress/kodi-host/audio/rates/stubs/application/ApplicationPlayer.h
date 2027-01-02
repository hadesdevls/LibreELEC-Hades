// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
#pragma once
#include <atomic>
class CApplicationPlayer
{
public:
  static inline std::atomic<bool> playing{false};
  bool IsPlaying() const { return playing; }
};
