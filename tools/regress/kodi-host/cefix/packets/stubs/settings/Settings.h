// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades

#pragma once
class CSettings
{
public:
  static constexpr auto SETTING_AUDIOOUTPUT_HADESDIALNORM = "audiooutput.hadesdialnorm";
  bool GetBool(const char*) { return false; }
};
