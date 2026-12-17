// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <format>
#include <iostream>

constexpr int LOGINFO = 1;
struct CLog
{
  template<typename... Args>
  static void Log(int, std::string_view fmt, Args&&... args)
  {
    std::cout << std::vformat(fmt, std::make_format_args(args...)) << std::endl;
  }
};
