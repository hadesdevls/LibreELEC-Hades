/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include <string>

//! (of plain text, as the tags and the names of the test are)
struct CCharsetConverter
{
  static bool utf8ToW(const std::string& from, std::wstring& to, bool = true, bool = false, bool = false)
  {
    to.assign(from.begin(), from.end());
    return true;
  }
  static bool wToUTF8(const std::wstring& from, std::string& to, bool = false)
  {
    to.assign(from.begin(), from.end());
    return true;
  }
};
inline CCharsetConverter g_charsetConverter;
