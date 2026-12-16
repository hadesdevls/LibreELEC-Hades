/*
 *  Copyright (C) 2026 LibreELEC Hades
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#pragma once

#include "../host_stubs.h"

class CSpecialProtocol
{
public:
  //! special://xbmc/ is the folder of the test; any other path is a path already
  static std::string TranslatePath(const std::string& path)
  {
    constexpr std::string_view XBMC = "special://xbmc/";
    return path.starts_with(XBMC) ? g_hostXbmc + "/" + path.substr(XBMC.size()) : path;
  }
  static std::string TranslatePathConvertCase(const std::string& path)
  {
    return TranslatePath(path);
  }
};
