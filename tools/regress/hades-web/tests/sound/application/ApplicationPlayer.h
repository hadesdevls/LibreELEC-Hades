// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
#pragma once

#include <atomic>

class CApplicationPlayer
{
public:
  bool IsPlaying() const { return plays; }
  static inline std::atomic<bool> plays{false};
};
