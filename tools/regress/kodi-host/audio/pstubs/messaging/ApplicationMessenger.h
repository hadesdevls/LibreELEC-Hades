// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
#pragma once
// host tests of the music player: the messages it posts go nowhere
#include <cstdint>
#define TMSG_SWITCHTOFULLSCREEN 1
namespace KODI::MESSAGING
{
class CApplicationMessenger
{
public:
  template<typename... Args>
  void PostMsg(uint32_t, Args&&...)
  {
  }
};
} // namespace KODI::MESSAGING
