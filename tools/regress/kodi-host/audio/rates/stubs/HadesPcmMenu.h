// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2027 LibreELEC Hades
// The dialogs of the menus of sound: the test says what is answered (engine_rates_menu.cpp)
#pragma once
#include "utils/StringUtils.h"

#include <cstdint>
#include <string>
namespace ActiveAE
{
class CActiveAE;
}
namespace AE::SOUND::MENU
{
std::string Label(uint32_t id);
// (what it would say: its number, and what it is given)
template<class... Values>
std::string Label(uint32_t id, const Values&... values)
{
  std::string text = Label(id);
  ((text += std::string("|") + values), ...);
  return text;
}
void Say(const std::string& title, const std::string& text);
bool Ask(const std::string& title, const std::string& text);
ActiveAE::CActiveAE* Engine();
} // namespace AE::SOUND::MENU
